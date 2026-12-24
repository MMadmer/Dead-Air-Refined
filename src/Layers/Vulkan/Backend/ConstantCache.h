// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Layers/Vulkan/Core/gvk_constants.h"

#include <algorithm>
#include <atomic>
#include <bit>

namespace xray::render
{
// How long the value holds that a setup gives a constant (R_constant_setup).
enum class ConstantRate : u8
{
    Frame, // until the state of the frame changes
    View, // until that or the view of the context changes
    Draw, // until the next pass
};

// The states that the values of the constants follow. Every state has a number of its own, whichever context meets it:
// backends that share a context's values do not take the view of one for that of another.
class ConstantEpoch
{
    static inline std::atomic<u64> s_last{0};
    static inline std::atomic<u64> s_frame{0};

public:
    static u64 next() { return s_last.fetch_add(1, std::memory_order_relaxed) + 1; }

    // What is drawn outside of a frame finds nothing settled: every table sets all of its constants.
    static u64 frame()
    {
        const u64 current = s_frame.load(std::memory_order_acquire);
        return current ? current : next();
    }

    // The main thread's.
    static void frame_begin() { s_frame.store(next(), std::memory_order_release); }
    static void frame_end() { s_frame.store(0, std::memory_order_release); }
    // Said within a frame after what its constants are made from has changed.
    static void frame_changed()
    {
        if (s_frame.load(std::memory_order_relaxed))
            frame_begin();
    }
};

// What one context gives a constant buffer. The values stay from draw to draw; they go into the frame's memory when they
// changed, or when the frame they were written in has ended.
class ConstantValues
{
    u8* m_data;
    u32 m_size;
    bool m_compare;
    bool m_dirty{true};
    u64 m_frame{u64(-1)};
    gvk::Constants m_written;

    // The members that hold what their setups gave them in an epoch, a bit each.
    struct Kept
    {
        u64 epoch{};
        xr_vector<u64> members;
    };
    Kept m_kept[u32(ConstantRate::Draw)];

public:
    // members: of the buffer, for those that setups fill. compare: a value set again to what it is does not count as a
    // change.
    explicit ConstantValues(u32 size, u32 members = 0, bool compare = true)
        : m_data(static_cast<u8*>(xr_malloc(size))), m_size(size), m_compare(compare)
    {
        memset(m_data, 0, size);
        for (Kept& kept : m_kept)
            kept.members.resize(member_words(members));
    }
    ~ConstantValues() { xr_free(m_data); }
    ConstantValues(const ConstantValues&) = delete;
    ConstantValues& operator=(const ConstantValues&) = delete;

    u32 size() const { return m_size; }
    bool dirty() const { return m_dirty; }
    const gvk::Constants& written() const { return m_written; }

    ICF void update(u32 offset, const void* data, size_t size)
    {
        VERIFY(offset + size <= m_size);
        u8* destination = m_data + offset;
        if (!m_dirty && m_compare && !memcmp(destination, data, size))
            return;
        memcpy(destination, data, size);
        m_dirty = true;
    }

    static constexpr u32 member_words(u32 members) { return (members + 63) / 64; }
    u32 member_words() const { return u32(m_kept[0].members.size()); }

    // The setup of the member has given it the value of the epoch.
    void keep(ConstantRate rate, u64 epoch, u32 member)
    {
        Kept& kept = m_kept[u32(rate)];
        if (kept.epoch != epoch)
        {
            kept.epoch = epoch;
            std::fill(kept.members.begin(), kept.members.end(), 0);
        }
        kept.members[member / 64] |= u64(1) << member % 64;
    }

    // Another value goes into the member: its setup has to give it again.
    ICF void overwrite(u32 member)
    {
        for (Kept& kept : m_kept)
            kept.members[member / 64] &= ~(u64(1) << member % 64);
    }

    ICF bool keeps(ConstantRate rate, u64 epoch, u32 member) const
    {
        const Kept& kept = m_kept[u32(rate)];
        return kept.epoch == epoch && kept.members[member / 64] >> member % 64 & 1;
    }

    // All of the members, a bit each.
    ICF bool keeps_all(ConstantRate rate, u64 epoch, const u64* members) const
    {
        const Kept& kept = m_kept[u32(rate)];
        const u64 current = kept.epoch == epoch ? ~u64(0) : 0;
        u64 missing = 0;
        for (size_t i = 0; i < kept.members.size(); ++i)
            missing |= members[i] & ~(kept.members[i] & current);
        return !missing;
    }

    // The values themselves, for a caller that fills them in place. Null when they would not hold `size` bytes there.
    ICF void* access(u32 offset, size_t size)
    {
        if (offset + size > m_size)
            return nullptr;
        m_dirty = true;
        return m_data + offset;
    }

    // False when the frame has no memory for them: they read as zeros until the next attempt.
    template <typename Context>
    bool write(Context& context, u64 frame)
    {
        if (!m_dirty && m_frame == frame)
            return true;
        m_frame = frame;
        m_dirty = !context.WriteConstants(m_data, m_size, m_written);
        return !m_dirty;
    }
};

// The distinct constant buffers of a table, each with the slots it fills, and the buffer behind every slot.
struct ConstantLayout
{
    static constexpr u32 kStages = u32(gvk::Stage::Count);
    static constexpr u32 kSlots = 16; // of a stage: what the four bits of R_constant::destination tell apart
    static constexpr u32 kBuffers = 64;
    static constexpr u8 kNone = 0xff;

    struct Slot
    {
        gvk::Stage stage;
        u8 slot;
    };
    struct Buffer
    {
        u8 first, count; // in `slots`
    };
    xr_vector<Buffer> buffers;
    xr_vector<Slot> slots;
    u8 index[kStages][kSlots];

    ConstantLayout() { memset(index, kNone, sizeof(index)); }

    // Answers the buffers in the order of `buffers`. More than kBuffers are left out.
    template <typename T>
    xr_vector<T*> build(T* const (&bound)[kStages][kSlots])
    {
        *this = ConstantLayout();
        xr_vector<T*> distinct;
        for (u32 i = 0; i < kStages * kSlots; ++i)
        {
            T* buffer = bound[i / kSlots][i % kSlots];
            if (!buffer || index[i / kSlots][i % kSlots] != kNone || distinct.size() == kBuffers)
                continue;
            const u8 first = u8(slots.size());
            for (u32 k = i; k < kStages * kSlots; ++k)
            {
                if (bound[k / kSlots][k % kSlots] != buffer)
                    continue;
                index[k / kSlots][k % kSlots] = u8(distinct.size());
                slots.push_back({gvk::Stage(k / kSlots), u8(k % kSlots)});
            }
            buffers.push_back({first, u8(slots.size() - first)});
            distinct.push_back(buffer);
        }
        return distinct;
    }
};

// The constants of one command list: which buffers of the table in use a draw has to write or bind, and what the context
// has bound already.
class ConstantCache
{
    const ConstantLayout* m_layout{};
    u64 m_all{};
    u64 m_pending{};
    u64 m_frame{};
    ConstantValues* m_values[ConstantLayout::kBuffers];
    gvk::Constants m_bound[ConstantLayout::kStages][ConstantLayout::kSlots];
    gvk::ConstantBinding m_bindings[ConstantLayout::kStages * ConstantLayout::kSlots];

public:
    // values(i): the values of the layout's buffer i in this context.
    template <typename Values>
    void use(const ConstantLayout* layout, Values&& values)
    {
        const u32 count = layout ? u32(layout->buffers.size()) : 0;
        for (u32 i = 0; i < count; ++i)
            m_values[i] = values(i);
        m_layout = layout;
        m_all = count == 64 ? ~u64(0) : (u64(1) << count) - 1;
        m_pending = m_all;
    }

    // Another hand set the context: no table is in use and nothing is known to be bound.
    void forget()
    {
        m_layout = nullptr;
        m_all = m_pending = 0;
        for (auto& stage : m_bound)
            std::fill(std::begin(stage), std::end(stage), gvk::Constants{});
    }

    // fn(values): the values behind a slot of a stage. A slot the table leaves empty is passed over.
    template <typename Fn>
    ICF void change(gvk::Stage stage, u32 slot, Fn&& fn)
    {
        const u32 i = m_layout ? m_layout->index[u32(stage)][slot] : ConstantLayout::kNone;
        if (i == ConstantLayout::kNone)
            return;
        fn(*m_values[i]);
        m_pending |= u64(m_values[i]->dirty()) << i;
    }

    // Whether the buffers of the table hold what setups gave the members in the epoch: a bit each, buffer after buffer in
    // the order of the layout's.
    ICF bool keeps_all(ConstantRate rate, u64 epoch, const u64* members) const
    {
        const size_t count = m_layout ? m_layout->buffers.size() : 0;
        for (size_t i = 0; i < count; ++i)
        {
            if (!m_values[i]->keeps_all(rate, epoch, members))
                return false;
            members += m_values[i]->member_words();
        }
        return true;
    }

    // Right before each draw and dispatch.
    template <typename Context>
    ICF void flush(Context& context)
    {
        const u64 frame = context.Frame();
        if (frame != m_frame)
        {
            m_frame = frame;
            m_pending = m_all;
        }
        if (m_pending)
            send(context);
    }

private:
    template <typename Context>
    void send(Context& context)
    {
        u32 count = 0;
        u64 refused = 0;
        for (u64 rest = m_pending; rest; rest &= rest - 1)
        {
            const u32 i = u32(std::countr_zero(rest));
            if (!m_values[i]->write(context, m_frame))
                refused |= u64(1) << i;
            const gvk::Constants& written = m_values[i]->written();
            const ConstantLayout::Buffer buffer = m_layout->buffers[i];
            for (u32 s = buffer.first; s < u32(buffer.first) + buffer.count; ++s)
            {
                const ConstantLayout::Slot at = m_layout->slots[s];
                gvk::Constants& bound = m_bound[u32(at.stage)][at.slot];
                if (bound == written)
                    continue;
                bound = written;
                m_bindings[count++] = {written, at.slot, at.stage};
            }
        }
        m_pending = refused;
        if (count)
            context.SetConstants(m_bindings, count);
    }
};
} // namespace xray::render

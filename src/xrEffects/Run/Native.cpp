// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Native.h"
#include "Assembler.h"

#include "xrCore/Platform/Memory.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace effects
{
CodeMemory::CodeMemory(const std::vector<u8>& code) : m_bytes(code.size())
{
    m_pages = Platform::reserve_pages(m_bytes);
    if (!m_pages || !Platform::commit_pages(m_pages, m_bytes))
        xrDebug::Fatal(DEBUG_INFO, "No memory for the code of an effect, %zu bytes", m_bytes);
    std::memcpy(m_pages, code.data(), m_bytes);
    if (!Platform::make_code(m_pages, m_bytes))
        xrDebug::Fatal(DEBUG_INFO, "The system lets no code of an effect run");
}

CodeMemory::~CodeMemory() { Platform::release_pages(m_pages, m_bytes); }

namespace
{
using namespace x64;

#ifdef _WIN32
constexpr Gpr frame_register = rcx;
constexpr u32 first_kept = 6; // of the registers a function has to leave as they were
constexpr u32 kept = 10;
#else
constexpr Gpr frame_register = rdi;
constexpr u32 first_kept = 16;
constexpr u32 kept = 0;
#endif
constexpr Gpr attributes_register = rax, instance_register = rdx, constants_register = r8, tables_register = r9, room_register = r10,
              place_register = r11; // the bytes of a column behind the lanes of this round

constexpr u32 registers = 16;
constexpr u32 register_bytes = 32;
constexpr u32 never = ~0u;

bool is_leaf(const Op op) { return op == Op::Constant || op == Op::Input || op == Op::Attribute || op == Op::Lane; }
bool is_scalar(const Op op) { return op == Op::Constant || op == Op::Input; }

class Writer
{
    const Program& m_program;
    const u32 m_lanes;
    NativeProgram m_made;
    Assembler m_code;

    std::vector<u32> m_uses;
    std::vector<u32> m_piece; // the piece a step belongs to
    std::vector<std::vector<u32>> m_readers; // the places a step is read at, last first

    static constexpr u32 not_spilled = no_node;
    struct Value
    {
        u8 ymm = 0xff;
        bool pinned = false; // stays in its register for the whole piece
        u32 spilled = not_spilled;
    };
    std::vector<Value> m_values;
    std::array<u32, registers> m_holds{}; // the step a register holds, + 1
    u32 m_locked = 0;                     // registers of the instruction being written
    std::vector<u32> m_free_spills;
    std::vector<u32> m_dying_spills; // read by the instruction being written: free behind it
    u32 m_spills = 0; // of this piece
    u32 m_now = 0;

    std::vector<size_t> m_begins; // of the pieces in the code

    u32 stride() const { return m_lanes * sizeof(float); }

    Memory memory_of(const u32 step) const
    {
        const Step& s = m_program->steps[step];
        switch (s.op)
        {
        case Op::Constant: return {constants_register, no_index, s32(s.a * sizeof(float))};
        case Op::Input: return {instance_register, no_index, s32(s.a * instance_lanes * sizeof(float))};
        case Op::Attribute: return {attributes_register, place_register, s32(s.a * stride())};
        default: return m_made.column_of[step] != no_node ? column_at(m_made.column_of[step]) : spill_at(m_values[step].spilled);
        }
    }
    static Memory column_at(const u32 column)
    {
        return {room_register, place_register, s32(column * page_lanes * sizeof(float))};
    }
    Memory spill_at(const u32 spill) const
    {
        return {room_register, no_index, s32(m_made.columns * page_lanes * sizeof(float) + spill * register_bytes)};
    }

    u32 next_use(const u32 step) const { return m_readers[step].empty() ? never : m_readers[step].back(); }

    // Whether the value can be read again without having been put away.
    bool is_in_memory(const u32 step) const
    {
        return is_leaf(m_program->steps[step].op) || m_values[step].spilled != not_spilled || m_made.column_of[step] != no_node;
    }

    void let_go(const u32 step)
    {
        Value& value = m_values[step];
        if (value.ymm != 0xff)
            m_holds[value.ymm] = 0;
        value.ymm = 0xff;
    }

    u8 free_register()
    {
        u8 best = 0xff;
        u32 farthest = 0;
        for (u8 r = 0; r < registers; ++r)
        {
            if (!m_holds[r] && !(m_locked >> r & 1))
                return r;
            if (!m_holds[r] || m_locked >> r & 1 || m_values[m_holds[r] - 1].pinned)
                continue;
            // The one that is needed last goes; of two alike the one that need not be written.
            const u32 step = m_holds[r] - 1;
            const u32 when = next_use(step) * 2 + is_in_memory(step);
            if (best == 0xff || when > farthest)
            {
                best = r;
                farthest = when;
            }
        }
        R_ASSERT2(best != 0xff, "An effect's instruction found no register");
        const u32 step = m_holds[best] - 1;
        if (!is_in_memory(step))
        {
            u32 spill = m_spills;
            if (m_free_spills.empty())
                m_made.spilled = std::max(m_made.spilled, ++m_spills);
            else
            {
                spill = m_free_spills.back();
                m_free_spills.pop_back();
            }
            m_values[step].spilled = spill;
            m_code.op(Form::Ps0F, 0x11, best, 0, spill_at(spill));
        }
        let_go(step);
        return best;
    }

    void hold(const u32 step, const u8 ymm)
    {
        m_holds[ymm] = step + 1;
        m_values[step].ymm = ymm;
        m_locked |= 1u << ymm;
    }

    void bring(const u32 step, const u8 ymm)
    {
        if (is_scalar(m_program->steps[step].op))
            m_code.op(Form::Int0F38, 0x18, ymm, 0, memory_of(step)); // vbroadcastss
        else
            m_code.op(Form::Ps0F, 0x10, ymm, 0, memory_of(step)); // vmovups
    }

    // The register a step's value is in; it stays there while the instruction is written.
    u8 in_register(const u32 step)
    {
        if (m_values[step].ymm == 0xff)
        {
            const u8 ymm = free_register();
            bring(step, ymm);
            hold(step, ymm);
        }
        m_locked |= 1u << m_values[step].ymm;
        return m_values[step].ymm;
    }

    // Whether an instruction reads the value from memory itself: it is there in whole registers and not needed again soon.
    bool is_read_in_place(const u32 step) const
    {
        const Op op = m_program->steps[step].op;
        return m_values[step].ymm == 0xff && !is_scalar(op) && is_in_memory(step) && is_last_use(step);
    }
    bool is_last_use(const u32 step) const { return m_readers[step].size() == 1; }

    void read_at(const u32 step)
    {
        auto& readers = m_readers[step];
        while (!readers.empty() && readers.back() <= m_now)
            readers.pop_back();
        if (!readers.empty() || m_values[step].pinned)
            return;
        let_go(step);
        if (m_values[step].spilled != not_spilled)
        {
            m_dying_spills.push_back(m_values[step].spilled);
            m_values[step].spilled = not_spilled;
        }
    }

    u8 result(const u32 step)
    {
        m_locked = 0;
        const u8 ymm = free_register();
        hold(step, ymm);
        return ymm;
    }

    void two(const Form form, const u8 code, const u32 step, u32 a, u32 b, const bool either_way)
    {
        if (either_way && is_read_in_place(a) && !is_read_in_place(b))
            std::swap(a, b);
        const u8 left = in_register(a);
        if (b != a && is_read_in_place(b))
        {
            const Memory right = memory_of(b);
            read(a, b);
            m_code.op(form, code, result(step), left, right);
            return;
        }
        const u8 right = in_register(b);
        read(a, b);
        m_code.op(form, code, result(step), left, Ymm(right));
    }

    template <typename... Steps>
    void read(const Steps... steps)
    {
        (read_at(steps), ...);
    }

    void one(const Form form, const u8 code, const u32 step, const u32 a)
    {
        if (is_read_in_place(a))
        {
            const Memory from = memory_of(a);
            read(a);
            m_code.op(form, code, result(step), 0, from);
            return;
        }
        const u8 from = in_register(a);
        read(a);
        m_code.op(form, code, result(step), 0, Ymm(from));
    }

    void compare(const u32 step, const u8 how)
    {
        const Step& s = m_program->steps[step];
        two(Form::Ps0F, 0xc2, step, s.a, s.b, false);
        m_code.number(how);
    }

    // a * b + c and its kin: the result takes the place of a factor or of the sum.
    void fused(const u32 step, const u8 opcode_213)
    {
        const Step& s = m_program->steps[step];
        u32 a = s.a, b = s.b;
        const u32 c = s.c;
        const u8 opcode_231 = opcode_213 + 0x10, opcode_132 = opcode_213 - 0x10;
        const auto dies = [&](const u32 of) { return is_last_use(of) && !m_values[of].pinned; };

        // One of the three may be read from memory.
        if (is_read_in_place(a) && a != b)
            std::swap(a, b);
        const bool b_in_memory = a != b && b != c && is_read_in_place(b);
        const u8 ra = in_register(a);
        const bool c_in_memory = !b_in_memory && c != a && c != b && is_read_in_place(c);
        const u8 rb = b_in_memory ? 0 : in_register(b);
        const u8 rc = c_in_memory ? 0 : in_register(c);
        const Memory mb = b_in_memory ? memory_of(b) : Memory{rax}, mc = c_in_memory ? memory_of(c) : Memory{rax};

        const bool a_free = dies(a) && a != b && a != c, b_free = !b_in_memory && dies(b) && a != b && b != c;
        const bool c_free = !c_in_memory && dies(c) && c != a && c != b;
        const u32 held = m_locked;
        read(a, b, c);
        const auto take_over = [&](const u8 ymm) {
            m_locked = 0;
            hold(step, ymm);
        };

        if (c_free)
        {
            take_over(rc);
            if (b_in_memory)
                m_code.op(Form::Int0F38, opcode_231, rc, ra, mb);
            else
                m_code.op(Form::Int0F38, opcode_231, rc, ra, Ymm(rb));
        }
        else if (a_free)
        {
            take_over(ra);
            if (b_in_memory)
                m_code.op(Form::Int0F38, opcode_132, ra, rc, mb);
            else if (c_in_memory)
                m_code.op(Form::Int0F38, opcode_213, ra, rb, mc);
            else
                m_code.op(Form::Int0F38, opcode_213, ra, rb, Ymm(rc));
        }
        else if (b_free)
        {
            take_over(rb);
            if (c_in_memory)
                m_code.op(Form::Int0F38, opcode_213, rb, ra, mc);
            else
                m_code.op(Form::Int0F38, opcode_213, rb, ra, Ymm(rc));
        }
        else
        {
            m_locked = held;
            const u8 to = free_register();
            take_over(to);
            m_code.op(Form::Ps0F, 0x28, to, 0, Ymm(ra)); // vmovaps
            if (b_in_memory)
                m_code.op(Form::Int0F38, opcode_132, to, rc, mb);
            else if (c_in_memory)
                m_code.op(Form::Int0F38, opcode_213, to, rb, mc);
            else
                m_code.op(Form::Int0F38, opcode_213, to, rb, Ymm(rc));
        }
    }

    void shift(const u32 step, const u8 kind)
    {
        const Step& s = m_program->steps[step];
        const u8 from = in_register(s.a);
        read(s.a);
        const u8 to = result(step);
        m_code.op(Form::Int0F, 0x72, kind, to, Ymm(from));
        m_code.number(u8(s.by));
    }

    void choose(const u32 step)
    {
        const Step& s = m_program->steps[step];
        const u8 condition = in_register(s.a), no = in_register(s.c), yes = in_register(s.b);
        read(s.a, s.b, s.c);
        m_code.op(Form::Int0F3A, 0x4a, result(step), no, Ymm(yes)); // vblendvps
        m_code.number(u8(condition << 4));
    }

    void gather(const u32 step)
    {
        const u8 index = in_register(m_program->steps[step].a);
        const u8 mask = free_register();
        m_locked |= 1u << mask;
        const u8 to = free_register();
        m_code.op(Form::Int0F, 0x76, mask, mask, Ymm(mask));
        // [tables + index * 4]: written by hand, for its index is a register of numbers.
        auto& bytes = m_code.bytes();
        bytes.insert(bytes.end(),
            {0xc4, u8((to < 8 ? 0x80 : 0) | (index < 8 ? 0x40 : 0) | 2), u8((~mask & 15) << 3 | 5), 0x92, u8((to & 7) << 3 | 4),
                u8(0x80 | (index & 7) << 3 | (tables_register & 7))});
        read(m_program->steps[step].a);
        m_locked = 0;
        hold(step, to);
    }

    bool of_floats(const u32 step) const { return m_program->steps[step].kind == Kind::Float || m_program->steps[step].kind == Kind::Truth; }

    void bits(const u32 step, const u8 whole_code, const u8 float_code, const bool either_way)
    {
        const Step& s = m_program->steps[step];
        // `a and not b` is written the other way round.
        const u32 a = s.op == Op::Without ? s.b : s.a, b = s.op == Op::Without ? s.a : s.b;
        if (of_floats(s.a) || of_floats(s.b))
            two(Form::Ps0F, float_code, step, a, b, either_way);
        else
            two(Form::Int0F, whole_code, step, a, b, either_way);
    }

    void write_step(const u32 step)
    {
        const Step& s = m_program->steps[step];
        m_now = step;
        m_locked = 0;
        m_free_spills.insert(m_free_spills.end(), m_dying_spills.begin(), m_dying_spills.end());
        m_dying_spills.clear();
        switch (s.op)
        {
        case Op::Add: two(Form::Ps0F, 0x58, step, s.a, s.b, true); break;
        case Op::Subtract: two(Form::Ps0F, 0x5c, step, s.a, s.b, false); break;
        case Op::Multiply: two(Form::Ps0F, 0x59, step, s.a, s.b, true); break;
        case Op::Divide: two(Form::Ps0F, 0x5e, step, s.a, s.b, false); break;
        case Op::MultiplyAdd: fused(step, 0xa8); break;
        case Op::MultiplySubtract: fused(step, 0xaa); break;
        case Op::SubtractMultiply: fused(step, 0xac); break;
        case Op::Smaller: two(Form::Ps0F, 0x5d, step, s.a, s.b, false); break;
        case Op::Larger: two(Form::Ps0F, 0x5f, step, s.a, s.b, false); break;
        case Op::Root: one(Form::Ps0F, 0x51, step, s.a); break;
        case Op::Floor:
            one(Form::Int0F3A, 0x08, step, s.a);
            m_code.number(9);
            break;
        case Op::Less: compare(step, 1); break;
        case Op::LessEqual: compare(step, 2); break;
        case Op::Equal: compare(step, 0); break;
        case Op::IntAdd: two(Form::Int0F, 0xfe, step, s.a, s.b, true); break;
        case Op::IntSubtract: two(Form::Int0F, 0xfa, step, s.a, s.b, false); break;
        case Op::IntMultiply: two(Form::Int0F38, 0x40, step, s.a, s.b, true); break;
        case Op::IntSmaller: two(Form::Int0F38, 0x39, step, s.a, s.b, true); break;
        case Op::IntLarger: two(Form::Int0F38, 0x3d, step, s.a, s.b, true); break;
        case Op::IntLess: two(Form::Int0F, 0x66, step, s.b, s.a, false); break; // b is greater than a
        case Op::IntEqual: two(Form::Int0F, 0x76, step, s.a, s.b, true); break;
        case Op::And: bits(step, 0xdb, 0x54, true); break;
        case Op::Or: bits(step, 0xeb, 0x56, true); break;
        case Op::Xor: bits(step, 0xef, 0x57, true); break;
        case Op::Without: bits(step, 0xdf, 0x55, false); break;
        case Op::ShiftLeft: shift(step, 6); break;
        case Op::ShiftRight: shift(step, 2); break;
        case Op::ShiftRightSigned: shift(step, 4); break;
        case Op::ToInt: one(Form::Rep0F, 0x5b, step, s.a); break;
        case Op::ToFloat: one(Form::Ps0F, 0x5b, step, s.a); break;
        case Op::Choose: choose(step); break;
        case Op::Table: gather(step); break;
        case Op::AsFloat: one(Form::Ps0F, 0x10, step, s.a); break; // a copy
        default: return; // leaves are read where they are needed
        }
        // What a later piece or a question reads goes into its column at once.
        if (m_made.column_of[step] != no_node)
            m_code.op(Form::Ps0F, 0x11, m_values[step].ymm, 0, column_at(m_made.column_of[step]));
        if (m_readers[step].empty())
            let_go(step);
    }

    // Into which piece a step falls, and which of them need a column.
    void divide()
    {
        const auto& steps = m_program->steps;
        u32 piece = 0;
        m_piece.resize(steps.size());
        for (u32 i = 0; i < steps.size(); ++i)
        {
            m_piece[i] = piece;
            piece += steps[i].op == Op::Call;
        }
        const u32 last = piece;
        m_made.column_of.assign(steps.size(), no_node);
        const auto give_column = [&](const u32 step) {
            if (m_made.column_of[step] == no_node)
                m_made.column_of[step] = m_made.columns++;
        };
        // (The lanes' numbers and what is the same for all and asked with are columns the runner fills.)
        for (u32 i = 0; i < steps.size(); ++i)
            if (steps[i].op == Op::Lane || steps[i].op == Op::Answer)
                give_column(i);
        const auto cross = [&](const u32 step, const u32 reader_piece) {
            if (!is_leaf(steps[step].op) && m_piece[step] != reader_piece)
                give_column(step);
        };
        for (u32 i = 0; i < steps.size(); ++i)
            for_operands(i, [&](const u32 of) { cross(of, m_piece[i]); });
        for (const u32 argument : m_program->arguments)
            if (steps[argument].op != Op::Attribute)
                give_column(argument);
        for (const Program::Write& write : m_program->writes)
            cross(write.step, last);
        if (m_program->alive != no_node)
            cross(m_program->alive, last);
        m_made.pieces.resize(last + 1);
    }

    template <typename Visit>
    void for_operands(const u32 step, Visit&& visit) const
    {
        const Step& s = m_program->steps[step];
        if (is_leaf(s.op) || s.op == Op::Call || s.op == Op::Answer)
            return;
        visit(s.a);
        switch (s.op)
        {
        case Op::Root:
        case Op::Floor:
        case Op::ShiftLeft:
        case Op::ShiftRight:
        case Op::ShiftRightSigned:
        case Op::ToInt:
        case Op::ToFloat:
        case Op::AsFloat:
        case Op::Table: return;
        case Op::MultiplyAdd:
        case Op::MultiplySubtract:
        case Op::SubtractMultiply:
        case Op::Choose: visit(s.c); [[fallthrough]];
        default: visit(s.b);
        }
    }

    // How many registers the values of a piece need at the most, leaves aside.
    u32 greatest_need(const u32 piece, const u32 end) const
    {
        u32 alive = 0, most = 0;
        for (u32 i = 0; i < m_program->steps.size(); ++i)
        {
            if (m_piece[i] != piece || is_leaf(m_program->steps[i].op) || m_program->steps[i].op == Op::Call)
                continue;
            for_operands(i, [&](const u32 of) {
                if (!is_leaf(m_program->steps[of].op) && !m_readers[of].empty() && m_readers[of].front() == i)
                    alive -= alive ? 1 : 0;
            });
            ++alive;
            most = std::max(most, alive);
        }
        return std::min(most, end);
    }

    void write_piece(const u32 piece)
    {
        const auto& steps = m_program->steps;
        const u32 count = u32(steps.size());
        const bool is_last = piece + 1 == m_made.pieces.size();
        for (auto& readers : m_readers)
            readers.clear();
        m_holds.fill(0);
        for (Value& value : m_values)
            value = {};
        m_free_spills.clear();
        m_dying_spills.clear();
        m_spills = 0;

        // (Last first: the next one is at the back.)
        if (is_last)
        {
            if (m_program->alive != no_node)
                m_readers[m_program->alive].push_back(count + u32(m_program->writes.size()));
            for (u32 i = u32(m_program->writes.size()); i--;)
                m_readers[m_program->writes[i].step].push_back(count + i);
        }
        for (u32 i = count; i--;)
            if (m_piece[i] == piece)
                for_operands(i, [&](const u32 of) {
                    if (m_readers[of].empty() || m_readers[of].back() != i)
                        m_readers[of].push_back(i);
                });

        m_code.align(32);
        m_begins.push_back(m_code.here());
        // Into the frame and not on the stack: a function that leaves the stack alone needs no record for who walks over it.
        const auto kept_at = [](const u32 i) { return Memory{frame_register, no_index, s32(offsetof(NativeFrame, kept) + i * 16)}; };
        for (u32 i = 0; i < kept; ++i)
            m_code.op(Form::Ps0F, 0x11, u8(first_kept + i), 0, kept_at(i), false);
        m_code.load(attributes_register, frame_register, offsetof(NativeFrame, attributes));
        m_code.load(instance_register, frame_register, offsetof(NativeFrame, instance));
        m_code.load(constants_register, frame_register, offsetof(NativeFrame, constants));
        m_code.load(tables_register, frame_register, offsetof(NativeFrame, tables));
        m_code.load(room_register, frame_register, offsetof(NativeFrame, room));
        m_code.clear(place_register);

        // What is the same for every particle stays in the registers nothing else needs, the most read first.
        if (m_lanes > instance_lanes)
        {
            const u32 need = greatest_need(piece, registers) + 3;
            std::vector<u32> same;
            for (u32 i = 0; i < count; ++i)
                if (is_scalar(steps[i].op) && !m_readers[i].empty())
                    same.push_back(i);
            std::ranges::stable_sort(same, std::greater{}, [&](const u32 i) { return m_readers[i].size(); });
            const u32 room = need < registers ? registers - need : 0;
            for (u32 i = 0; i < std::min<size_t>(room, same.size()); ++i)
            {
                const u8 ymm = u8(registers - 1 - i);
                bring(same[i], ymm);
                hold(same[i], ymm);
                m_values[same[i]].pinned = true;
            }
        }

        m_code.align(16);
        const size_t loop = m_code.here();
        for (u32 i = 0; i < count; ++i)
            if (m_piece[i] == piece)
                write_step(i);

        if (is_last)
        {
            // Results apart are written through the register of the tables, which are read no more in this round.
            const Gpr results = m_program->apart ? tables_register : attributes_register;
            if (m_program->apart)
                m_code.load(tables_register, frame_register, offsetof(NativeFrame, results));
            for (u32 i = 0; i < m_program->writes.size(); ++i)
            {
                const auto& [slot, step] = m_program->writes[i];
                m_now = count + i;
                m_locked = 0;
                const u8 from = in_register(step);
                m_code.op(Form::Ps0F, 0x11, from, 0, Memory{results, place_register, s32(slot * stride())});
                read(step);
            }
            if (m_program->apart)
                m_code.load(tables_register, frame_register, offsetof(NativeFrame, tables));
            if (m_program->alive != no_node)
            {
                // Eight bits of the lanes into their byte of the frame.
                m_now = count + u32(m_program->writes.size());
                m_locked = 0;
                write_alive(in_register(m_program->alive));
            }
        }

        m_code.add(place_register, register_bytes);
        m_code.compare(place_register, frame_register, offsetof(NativeFrame, bytes));
        m_code.jump_below(loop);
        for (u32 i = 0; i < kept; ++i)
            m_code.op(Form::Ps0F, 0x10, u8(first_kept + i), 0, kept_at(i), false);
        m_code.vzeroupper();
        m_code.ret();
    }

    // A bit for each lane, eight of them a byte of the frame's `alive`.
    void write_alive(const u8 ymm)
    {
        const auto put = [this](const std::initializer_list<u32> code) {
            for (const u32 byte : code)
                m_code.number(u8(byte));
        };
        m_code.op(Form::Ps0F, 0x50, rax, 0, Ymm(ymm)); // vmovmskps eax, ymm
        put({0x49, 0xc1, 0xeb, 5});                    // shr r11, 5
        put({0x42, 0x88, 0x44, (place_register & 7u) << 3 | (frame_register & 7u), offsetof(NativeFrame, alive)}); // mov [frame + r11 + alive], al
        put({0x49, 0xc1, 0xe3, 5}); // shl r11, 5
        m_code.load(attributes_register, frame_register, offsetof(NativeFrame, attributes));
    }

public:
    Writer(const Program& program, const u32 lanes_of_page) : m_program(program), m_lanes(lanes_of_page) {}

    NativeProgram make()
    {
        divide();
        m_readers.resize(m_program->steps.size());
        m_values.resize(m_program->steps.size());
        for (u32 piece = 0; piece < m_made.pieces.size(); ++piece)
            write_piece(piece);
        m_made.memory = std::make_unique<CodeMemory>(m_code.bytes());
        for (u32 piece = 0; piece < m_made.pieces.size(); ++piece)
            m_made.pieces[piece] = reinterpret_cast<NativeCode>(reinterpret_cast<uintptr_t>(m_made.memory->begin() + m_begins[piece]));
        return std::move(m_made);
    }
};
} // namespace

NativeProgram write_native(const Program& program, const u32 lanes_of_page) { return Writer(program, lanes_of_page).make(); }
} // namespace effects

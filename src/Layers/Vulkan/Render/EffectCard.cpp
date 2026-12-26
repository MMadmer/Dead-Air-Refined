// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#pragma hdrstop

#include "EffectCard.h"

#include "Layers/Vulkan/Core/gvk_commands.h"
#include "Layers/Vulkan/Core/vk_api.h"
#include "Layers/Vulkan/Shader/gvk_shader.h"

#include "xrEffects/Program/Tables.h"

#include <bit>

namespace xray::render
{
namespace card = effects::card;

void EffectCard::Words::drop()
{
    _RELEASE(write);
    _RELEASE(read);
    _RELEASE(buffer);
    capacity = 0;
}

bool EffectCard::Words::reserve(gvk::Context* const context, const u32 words, const bool kept, const u32 more_uses)
{
    if (words <= capacity)
        return true;
    Words grown;
    const u32 count = std::bit_ceil(std::max(words, 1024u));
    gvk::BufferDesc desc{};
    desc.ByteWidth = count * sizeof(u32);
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE | gvk::BIND_UNORDERED_ACCESS;
    desc.MiscFlags = gvk::RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS | more_uses;
    gvk::ShaderResourceViewDesc read_desc{};
    read_desc.Format = gvk::FORMAT_R32_TYPELESS;
    read_desc.ViewDimension = gvk::SRV_DIMENSION_BUFFEREX;
    read_desc.BufferEx.Flags = gvk::BUFFEREX_SRV_FLAG_RAW;
    read_desc.BufferEx.NumElements = count;
    gvk::UnorderedAccessViewDesc write_desc{};
    write_desc.Format = gvk::FORMAT_R32_TYPELESS;
    write_desc.ViewDimension = gvk::UAV_DIMENSION_BUFFER;
    write_desc.Buffer.Flags = gvk::BUFFER_UAV_FLAG_RAW;
    write_desc.Buffer.NumElements = count;
    if (gvk::Failed(HW.pDevice->CreateBuffer(&desc, nullptr, &grown.buffer)) ||
        gvk::Failed(HW.pDevice->CreateShaderResourceView(grown.buffer, &read_desc, &grown.read)) ||
        gvk::Failed(HW.pDevice->CreateUnorderedAccessView(grown.buffer, &write_desc, &grown.write)))
        return false;
    grown.capacity = count;
    if (kept && capacity)
    {
        const gvk::Box all{0, 0, 0, u32(capacity * sizeof(u32)), 1, 1};
        context->CopySubresourceRegion(grown.buffer, 0, 0, 0, 0, buffer, 0, &all);
    }
    std::swap(buffer, grown.buffer);
    std::swap(read, grown.read);
    std::swap(write, grown.write);
    std::swap(capacity, grown.capacity);
    return true;
}

void EffectCard::Words::upload(gvk::Context* const context, const void* const data, const u32 words, const u32 at) const
{
    if (!words)
        return;
    const gvk::Box box{u32(at * sizeof(u32)), 0, 0, u32((at + words) * sizeof(u32)), 1, 1};
    context->UpdateSubresource(buffer, 0, &box, data, 0, 0);
}

template <typename Of>
bool EffectCard::Papers::upload(gvk::Context* const context, const Of& book, const std::span<const u32> orders_of)
{
    const auto put = [&](Words& to, const std::span<const u32> from) {
        if (!to.reserve(context, std::max(u32(from.size()), 1u)))
            return false;
        to.upload(context, from.data(), u32(from.size()));
        return true;
    };
    return put(entries, book.entries) && put(orders, orders_of) && put(words, book.words);
}

bool EffectCard::Create(const FindShader& find)
{
    m_shaders = {find("da_effect_sort_count"), find("da_effect_sort_rows"), find("da_effect_sort_move"), find("da_effect_card_sprites"),
        find("da_effect_card_args")};
    if (!m_shaders.count || !m_shaders.rows || !m_shaders.move || !m_shaders.sprites || !m_shaders.args)
        return false;
    m_is_made = true;
    card::on_kernels([this](const u32 number) { make(number); });
    return true;
}

void EffectCard::Destroy()
{
    if (!std::exchange(m_is_made, false))
        return;
    card::on_kernels(nullptr);
    for (gvk::ComputeShader*& shader : m_kernels)
        _RELEASE(shader);
    m_kernels.clear();
    for (Answer& answer : m_answers)
    {
        _RELEASE(answer.buffer);
        answer = {};
    }
    for (Papers* const papers : {&m_book, &m_sight})
        for (Words* const words : {&papers->entries, &papers->orders, &papers->words})
            words->drop();
    for (Words* const words : {&m_tables, &m_ground, &m_states, &m_counts, &m_told, &m_records, &m_seen, &m_keys, &m_other_keys, &m_sort_counts, &m_papers, &m_pieces, &m_args})
        words->drop();
    m_tables_count = 0;
}

void EffectCard::make(const u32 number)
{
    const std::span<const u32> code = card::code_of(number);
    gvk::shader::Reflection reflection;
    std::string error;
    gvk::ComputeShader* shader = nullptr;
    if (gvk::shader::Reflect(code.data(), code.size(), reflection, error))
    {
        std::vector<u8> container;
        gvk::shader::WriteContainer(reflection, code.data(), code.size(), container);
        if (gvk::Succeeded(HW.pDevice->CreateComputeShader(container.data(), container.size(), nullptr, &shader)))
            gvk::MakePipeline(HW.pDevice, shader);
        else
            error = "the device refused it";
    }
    if (!shader)
        Msg("! [effects] a kernel for the video card could not be made: %s", error.c_str());
    const std::scoped_lock hold(m_lock);
    if (m_kernels.size() <= number)
        m_kernels.resize(number + 1);
    m_kernels[number] = shader;
}

gvk::ComputeShader* EffectCard::kernel(const u32 number)
{
    const std::scoped_lock hold(m_lock);
    return number < m_kernels.size() ? m_kernels[number] : nullptr;
}

void EffectCard::go_over(gvk::Context* const context, const Papers& papers, const std::span<const card::Dispatch> dispatches,
    const std::array<const Words*, 5>& writes)
{
    gvk::ShaderResourceView* const reads[card::reads]{papers.entries.read, papers.orders.read, papers.words.read, m_tables.read};
    gvk::UnorderedAccessView* write_views[card::writes];
    for (u32 i = 0; i < card::writes; ++i)
        write_views[i] = writes[i]->write;
    gvk::SaveComputeSection(context, card::reads, card::writes);
    context->SetShaderResources(gvk::Stage::CS, 0, card::reads, reads);
    context->CSSetUnorderedAccessViews(0, card::writes, write_views, nullptr);
    const u32 beginning = card::beginning();
    constexpr u32 most_groups = 65535;
    for (const card::Dispatch& dispatch : dispatches)
    {
        gvk::ComputeShader* const shader = kernel(dispatch.kernel);
        if (!shader)
            continue;
        context->CSSetShader(shader);
        // The beginning goes over orders, 64 in a group, the others over a page in each.
        const bool of_orders = dispatch.kernel == beginning;
        const u32 step = of_orders ? most_groups * effects::page_lanes : most_groups;
        for (u32 done = 0; done < dispatch.count; done += step)
        {
            const card::Pass pass{dispatch.first + done, std::min(dispatch.count - done, step), {}};
            gvk::ConstantBinding constants{{}, 0, gvk::Stage::CS};
            if (!context->WriteConstants(&pass, sizeof(pass), constants.constants))
                continue;
            context->SetConstants(&constants, 1);
            context->Dispatch(of_orders ? (pass.count + effects::page_lanes - 1) / effects::page_lanes : pass.count, 1, 1);
        }
    }
    gvk::RestoreComputeSection(context);
}

bool EffectCard::Run(gvk::Context* const context, card::Keeper& keeper)
{
    // The curves and constants of new effects follow the old ones.
    if (const u32 count = effects::tables::size(); count != m_tables_count || !m_tables.capacity)
    {
        if (!m_tables.reserve(context, std::max(count, 1u), true))
            return false;
        m_tables.upload(context, effects::tables::begin() + m_tables_count, count - m_tables_count, m_tables_count);
        m_tables_count = count;
    }
    const card::Book& book = keeper.book();
    keeper.take();
    if (book.dispatches.empty())
        return true;
    if (!m_ground.reserve(context, keeper.ground_words(), true) || !m_states.reserve(context, keeper.states() * u32(sizeof(card::State) / sizeof(u32)), true) ||
        !m_counts.reserve(context, u32(book.counts.size())) || !m_told.reserve(context, book.told) || !m_keys.reserve(context, 1) ||
        !m_book.upload(context, book, {reinterpret_cast<const u32*>(book.orders.data()), book.orders.size() * (sizeof(card::Order) / sizeof(u32))}))
        return false;
    m_counts.upload(context, book.counts.data(), u32(book.counts.size()));
    go_over(context, m_book, book.dispatches, {&m_ground, &m_states, &m_counts, &m_told, &m_keys});
    ask(context, book.round, keeper.states());
    return true;
}

bool EffectCard::Look(gvk::Context* const context, const card::Sight& sight)
{
    if (sight.dispatches.empty())
        return true;
    const std::vector<u32> none(sight.drawings.size(), 0);
    if (!m_records.reserve(context, sight.records * effects::cells_in_record) || !m_keys.reserve(context, sight.keys * 2) ||
        !m_seen.reserve(context, u32(none.size())) ||
        !m_sight.upload(context, sight, {reinterpret_cast<const u32*>(sight.looks.data()), sight.looks.size() * (sizeof(card::Look) / sizeof(u32))}))
        return false;
    m_seen.upload(context, none.data(), u32(none.size()));
    go_over(context, m_sight, sight.dispatches, {&m_ground, &m_states, &m_seen, &m_records, &m_keys});
    return !sight.keys || sort(context, sight.keys, u32(sight.drawings.size()));
}

bool EffectCard::run(gvk::Context* const context, gvk::ComputeShader* const shader, const std::initializer_list<gvk::ShaderResourceView*> reads,
    gvk::UnorderedAccessView* const write, const std::array<u32, 4>& constants, const u32 groups)
{
    gvk::ConstantBinding binding{{}, 0, gvk::Stage::CS};
    if (!context->WriteConstants(constants.data(), sizeof(constants), binding.constants))
        return false;
    context->CSSetShader(shader);
    context->SetShaderResources(gvk::Stage::CS, 0, u32(reads.size()), reads.begin());
    context->CSSetUnorderedAccessViews(0, 1, &write, nullptr);
    context->SetConstants(&binding, 1);
    context->Dispatch(groups, 1, 1);
    return true;
}

// By the drawing, then the farthest first.
bool EffectCard::sort(gvk::Context* const context, const u32 keys, const u32 drawings)
{
    constexpr u32 part = 2048, digits = 256; // da_effect_sort.h
    const u32 parts = (keys + part - 1) / part, bits = card::depth_bits + u32(std::bit_width(drawings - 1));
    if (!m_other_keys.reserve(context, keys * 2) || !m_sort_counts.reserve(context, digits * (parts + 1)))
        return false;
    gvk::SaveComputeSection(context, 2, 1);
    bool done = true;
    for (u32 shift = 0; shift < bits && done; shift += 8)
    {
        const std::array constants{keys, parts, shift, 0u};
        done = run(context, m_shaders.count, {m_keys.read}, m_sort_counts.write, constants, parts) &&
            run(context, m_shaders.rows, {nullptr}, m_sort_counts.write, constants, digits) &&
            run(context, m_shaders.move, {m_keys.read, m_sort_counts.read}, m_other_keys.write, constants, parts);
        std::swap(m_keys.buffer, m_other_keys.buffer);
        std::swap(m_keys.read, m_other_keys.read);
        std::swap(m_keys.write, m_other_keys.write);
        std::swap(m_keys.capacity, m_other_keys.capacity);
    }
    gvk::RestoreComputeSection(context);
    return done;
}

bool EffectCard::Expand(gvk::Context* const context, const card::Sight& sight, const std::span<const u32> drawings, gvk::ShaderResourceView* const draws,
    gvk::UnorderedAccessView* const vertices, const u32 behind)
{
    std::vector<u32> papers;
    const auto put = [&](const auto& record) {
        const size_t at = papers.size();
        papers.resize(at + sizeof(record) / sizeof(u32));
        std::memcpy(papers.data() + at, &record, sizeof(record));
    };
    for (const card::Drawing& drawing : sight.drawings)
        put(Spread{drawing.records, drawing.sorted ? drawing.keys : ~0u, drawing.counter, behind + drawing.records});
    const u32 first_group = u32(papers.size());
    std::vector<Piece> pieces;
    for (const u32 number : drawings)
    {
        const card::Drawing& drawing = sight.drawings[number];
        for (u32 group = 0; group < drawing.room / effects::page_lanes; ++group)
            papers.push_back(card::entry_of(number, group));
        for (u32 before = 0; before < drawing.room; before += quads_in_piece)
            pieces.push_back({drawing.counter, before, (behind + drawing.records + before) * 4, std::min(drawing.room - before, quads_in_piece)});
    }
    const u32 groups = u32(papers.size()) - first_group;
    if (!groups)
        return true;
    if (!m_papers.reserve(context, u32(papers.size())) || !m_pieces.reserve(context, u32(pieces.size() * (sizeof(Piece) / sizeof(u32)))) ||
        !m_args.reserve(context, u32(pieces.size()) * (args_bytes / u32(sizeof(u32))), false, gvk::RESOURCE_MISC_DRAWINDIRECT_ARGS))
        return false;
    m_papers.upload(context, papers.data(), u32(papers.size()));
    m_pieces.upload(context, pieces.data(), u32(pieces.size() * (sizeof(Piece) / sizeof(u32))));
    gvk::SaveComputeSection(context, 5, 1);
    bool done = run(context, m_shaders.args, {m_pieces.read, m_seen.read}, m_args.write, {u32(pieces.size())}, (u32(pieces.size()) + 63) / 64);
    constexpr u32 most_groups = 65535;
    for (u32 first = 0; first < groups && done; first += most_groups)
        done = run(context, m_shaders.sprites, {draws, m_records.read, m_keys.read, m_seen.read, m_papers.read}, vertices, {first_group + first},
            std::min(groups - first, most_groups));
    gvk::RestoreComputeSection(context);
    return done;
}

// The states go back to the processor, which looks for them in the next frames.
void EffectCard::ask(gvk::Context* const context, const u32 round, const u32 states)
{
    Answer& answer = m_answers[m_next_answer];
    if (answer.under_way)
        return;
    if (answer.capacity < states)
    {
        _RELEASE(answer.buffer);
        answer.capacity = std::bit_ceil(std::max(states, 64u));
        gvk::BufferDesc desc{};
        desc.ByteWidth = answer.capacity * sizeof(card::State);
        desc.Usage = gvk::USAGE_STAGING;
        desc.CPUAccessFlags = gvk::CPU_ACCESS_READ;
        if (gvk::Failed(HW.pDevice->CreateBuffer(&desc, nullptr, &answer.buffer)))
        {
            answer = {};
            return;
        }
    }
    const gvk::Box all{0, 0, 0, u32(states * sizeof(card::State)), 1, 1};
    context->CopySubresourceRegion(answer.buffer, 0, 0, 0, 0, m_states.buffer, 0, &all);
    answer.count = states;
    answer.round = round;
    answer.under_way = true;
    m_next_answer = (m_next_answer + 1) % u32(m_answers.size());
}

void EffectCard::Hear(gvk::Context* const context, card::Keeper& keeper)
{
    for (u32 i = 0; i < m_answers.size(); ++i)
    {
        Answer& answer = m_answers[(m_next_answer + i) % m_answers.size()];
        if (!answer.under_way)
            continue;
        gvk::MappedSubresource mapped{};
        const gvk::Result result = context->Map(answer.buffer, 0, gvk::MAP_READ, gvk::MAP_FLAG_DO_NOT_WAIT, &mapped);
        if (result == gvk::Result::StillDrawing)
            break;
        answer.under_way = false;
        if (gvk::Failed(result))
            continue;
        keeper.answer(answer.round, {static_cast<const card::State*>(mapped.pData), answer.count});
        context->Unmap(answer.buffer, 0);
    }
}
} // namespace xray::render

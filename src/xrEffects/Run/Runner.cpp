// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Runner.h"
#include "Native.h"

#include "xrCore/Cpu.h"
#include "xrCore/Memory/Scratch.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <utility>

namespace effects
{
struct Runner::Native : NativeProgram
{};

bool has_native() { return simd::level() >= simd::Level::Avx2; }

Runner::Runner(const Program& program, const u32 page_lanes_, const bool native)
    : m_recipe(program.recipe), m_page_lanes(page_lanes_), m_mortal(program->alive != no_node), m_apart(program->apart)
{
    for (const Step& step : program->steps)
        if (step.op == Op::Attribute)
            m_attributes = std::max(m_attributes, step.a + 1);
    if (native && has_native())
        m_native = std::make_shared<Native>(write_native(program, page_lanes_));
    plan(program);
}
Runner::~Runner() = default;

std::shared_ptr<const Runner> Runner::of(const Program& program, const u32 page_lanes_)
{
    // A living runner keeps its recipe, so nothing else has that recipe's place in the memory.
    static std::mutex lock;
    static std::map<std::pair<const Recipe*, u32>, std::weak_ptr<const Runner>> all;
    const std::scoped_lock hold(lock);
    auto& known = all[{program.recipe.get(), page_lanes_}];
    auto runner = known.lock();
    if (!runner)
        known = runner = std::make_shared<const Runner>(program, page_lanes_);
    return runner;
}

// Gives the steps their columns. The machine code has made its own choice of them; the interpreter's are taken again as
// soon as nobody reads them any more, so that few of them are in use and stay near the processor.
void Runner::plan(const Program& program)
{
    const auto& steps = program->steps;
    std::vector<u32> column(steps.size(), no_node);
    std::vector<u32> free;
    std::vector<u32> uses = count_uses(program);
    if (m_native)
    {
        column = m_native->column_of;
        m_columns = m_native->columns;
    }
    const auto take = [&](const u32 step) {
        if (free.empty())
            column[step] = m_columns++;
        else
        {
            column[step] = free.back();
            free.pop_back();
        }
    };
    const auto is_shared = [&](const u32 step) {
        const Op op = steps[step].op;
        return op == Op::Constant || op == Op::Input || op == Op::Attribute || op == Op::Lane;
    };
    // An attribute's column is behind the room's: which number it has is known when those are counted.
    constexpr u32 of_attributes = 1u << 24;
    const auto read = [&](const u32 step) {
        if (!m_native && !--uses[step] && !is_shared(step))
            free.push_back(column[step]);
        return column[step];
    };

    for (u32 i = 0; i < steps.size(); ++i)
    {
        const Step& step = steps[i];
        if (step.op == Op::Attribute)
        {
            column[i] = of_attributes + step.a;
            continue;
        }
        if (is_shared(i))
        {
            if (!m_native)
                column[i] = m_columns++;
            if (column[i] != no_node)
                (step.op == Op::Constant ? m_constants : step.op == Op::Lane ? m_lanes : step.b ? m_told : m_inputs).push_back({u16(column[i]), step.a});
            continue;
        }
        if (step.op == Op::Call)
        {
            m_parts.push_back({u32(m_parts.empty() ? 0 : m_parts.back().end_work), u32(m_works.size()), nullptr});
            Call& call = m_calls.emplace_back();
            call.function = step.c;
            call.first_argument = u32(m_call_columns.size());
            call.arguments = step.b;
            // The function writes answers while it still reads arguments: the columns of these are free after it only.
            auto held = std::exchange(free, {});
            for (u32 k = 0; k < step.b; ++k)
                m_call_columns.push_back(read(program->arguments[step.a + k]));
            std::swap(free, held);
            // All the function has, also those nobody reads.
            u32 answers = 0;
            for (const FunctionValue& answer : world_function(step.c).answers)
                answers += answer.width;
            call.answers = answers;
            const size_t first = m_call_columns.size();
            m_call_columns.resize(first + answers, no_node);
            for (u32 k = i + 1; k < steps.size(); ++k)
                if (steps[k].op == Op::Answer && steps[k].a == i)
                {
                    if (!m_native)
                        take(k);
                    m_call_columns[first + steps[k].by] = column[k];
                }
            free.insert(free.end(), held.begin(), held.end());
            continue;
        }
        if (m_native || step.op == Op::Answer)
            continue;

        Work work{u8(step.op), u8(step.by), 0, 0, 0, 0};
        u32 operands[3]{};
        const bool one = step.op == Op::Root || step.op == Op::Floor || step.op == Op::ToInt || step.op == Op::ToFloat ||
            step.op == Op::Table || step.op == Op::AsFloat || step.op == Op::ShiftLeft || step.op == Op::ShiftRight ||
            step.op == Op::ShiftRightSigned;
        const bool three = step.op == Op::MultiplyAdd || step.op == Op::MultiplySubtract || step.op == Op::SubtractMultiply ||
            step.op == Op::Choose;
        operands[0] = read(step.a);
        if (!one)
            operands[1] = read(step.b);
        if (three)
            operands[2] = read(step.c);
        take(i);
        // Attributes are told apart by their highest bit until the room is counted.
        const auto place = [](const u32 at) { return u16(at >= of_attributes ? 0x8000 | (at - of_attributes) : at); };
        work.to = u16(column[i]);
        work.a = place(operands[0]);
        work.b = place(operands[1]);
        work.c = place(operands[2]);
        m_works.push_back(work);
    }
    m_parts.push_back({u32(m_parts.empty() ? 0 : m_parts.back().end_work), u32(m_works.size()), nullptr});
    R_ASSERT2(m_columns + m_attributes < 0x8000, "An effect's program has too many values");

    const auto settle = [&](const u32 at) { return at >= of_attributes && at != no_node ? m_columns + (at - of_attributes) : at; };
    if (m_native)
    {
        for (size_t i = 0; i < m_parts.size(); ++i)
            m_parts[i].code = reinterpret_cast<const void*>(m_native->pieces[i]);
    }
    else
    {
        for (Work& work : m_works)
            for (u16* const operand : {&work.a, &work.b, &work.c})
                if (*operand & 0x8000)
                    *operand = u16(m_columns + (*operand & 0x7fff));
        for (const Program::Write& write : program->writes)
            m_writes.push_back({write.slot, settle(column[write.step])});
        if (program->alive != no_node)
            m_alive = settle(column[program->alive]);
    }
    for (u32& at : m_call_columns)
        at = settle(at);
}

u64 Runner::run(const Turn& turn) const
{
    const ScratchScope scratch;
    const u32 rounded = (turn.lanes + 7) & ~7u;
    const size_t spilled = m_native ? m_native->spilled * size_t(8) : 0;
    float* const room = static_cast<float*>(scratch.take((m_columns * size_t(page_lanes) + spilled + 8) * sizeof(float), 64));
    // Machine code finds most numbers itself: the columns are for the interpreter, the questions and what is laid out beforehand.
    const bool needs_columns = !m_native || !m_calls.empty() || !m_constants.empty() || !m_inputs.empty() || !m_told.empty() || !m_lanes.empty();
    ScratchVector<float*> columns(scratch, needs_columns ? m_columns + m_attributes : 0);
    if (needs_columns)
    {
        for (u32 i = 0; i < m_columns; ++i)
            columns.push_back(room + i * page_lanes);
        for (u32 i = 0; i < m_attributes; ++i)
            columns.push_back(turn.attributes + i * m_page_lanes);
    }

    const auto bits_of = [](const float* at) { return *reinterpret_cast<const u32*>(at); };
    for (const Leaf& leaf : m_constants)
        simd::effects_interpreter->fill(columns[leaf.column], bits_of(turn.constants + leaf.place), rounded);
    for (const Leaf& leaf : m_inputs)
        simd::effects_interpreter->fill(columns[leaf.column], bits_of(turn.instance + leaf.place * instance_lanes), rounded);
    for (const Leaf& leaf : m_told)
        std::memcpy(columns[leaf.column], turn.instance + leaf.place * instance_lanes, rounded * sizeof(float));
    for (const Leaf& leaf : m_lanes)
        for (u32 i = 0; i < rounded; ++i)
            reinterpret_cast<u32*>(columns[leaf.column])[i] = i;

    NativeFrame frame;
    frame.attributes = turn.attributes;
    frame.instance = turn.instance;
    frame.constants = turn.constants;
    frame.tables = turn.tables;
    frame.results = turn.results;
    frame.room = room;
    frame.bytes = rounded * sizeof(float);
    frame.alive = 0;

    ScratchVector<float*> asked(scratch, m_calls.empty() ? 0 : 32);
    for (size_t i = 0; i < m_parts.size(); ++i)
    {
        const Part& part = m_parts[i];
        if (part.code)
            reinterpret_cast<NativeCode>(const_cast<void*>(part.code))(&frame);
        else
            simd::effects_interpreter->run(&m_works[0] + part.first_work, part.end_work - part.first_work, columns.data(), rounded, turn.tables);
        if (i == m_calls.size())
            break;
        const Call& call = m_calls[i];
        while (asked.size())
            asked.pop_back();
        for (u32 k = 0; k < call.arguments + call.answers; ++k)
        {
            const u32 at = m_call_columns[call.first_argument + k];
            asked.push_back(at == no_node ? nullptr : columns[at]);
        }
        world_function(call.function).processor(
            {turn.world, turn.teller, turn.instance, turn.holder, turn.grids, turn.lanes, reinterpret_cast<const u32*>(asked[0]), asked.data() + 1, call.arguments - 1,
                asked.data() + call.arguments, call.answers});
    }

    const u64 everyone = turn.lanes >= 64 ? ~0ull : (1ull << turn.lanes) - 1;
    if (m_native)
        return m_mortal ? frame.alive & everyone : everyone;
    for (const Program::Write& write : m_writes)
        std::memcpy((m_apart ? turn.results : turn.attributes) + write.slot * m_page_lanes, columns[write.step], rounded * sizeof(float));
    return m_alive == no_node ? everyone : simd::effects_interpreter->truths(columns[m_alive], rounded) & everyone;
}
} // namespace effects

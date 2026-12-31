// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Program.h"

#include <algorithm>
#include <bit>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace effects
{
u32 operands_of(const Op op)
{
    switch (op)
    {
    case Op::Constant:
    case Op::Input:
    case Op::Attribute:
    case Op::Lane:
    case Op::Call:
    case Op::Answer: return 0;
    case Op::Root:
    case Op::Floor:
    case Op::ShiftLeft:
    case Op::ShiftRight:
    case Op::ShiftRightSigned:
    case Op::ToInt:
    case Op::ToFloat:
    case Op::AsInt:
    case Op::AsFloat:
    case Op::Table:
    case Op::Sine:
    case Op::Cosine:
    case Op::Power2:
    case Op::Logarithm2:
    case Op::ArcSine:
    case Op::ArcCosine: return 1;
    case Op::MultiplyAdd:
    case Op::MultiplySubtract:
    case Op::SubtractMultiply:
    case Op::Choose: return 3;
    default: return 2;
    }
}

namespace
{
// Same bits under another name take no step.
Node behind(const Graph& graph, Node node)
{
    while (graph[node].op == Op::AsInt || graph[node].op == Op::AsFloat)
        node = graph[node].a;
    return node;
}

bool is_built_in(const Kind kind, const u32 bits)
{
    if (kind != Kind::Float)
        return true;
    const float value = std::bit_cast<float>(bits);
    return value == 0.f || value == 1.f || value == -1.f || value == 0.5f || value == 2.f;
}

class Assembler
{
    const Graph& m_graph;
    std::vector<u32> m_uses;
    std::vector<u32> m_place;
    std::vector<bool> m_folded; // a product its only reader takes in
    std::unordered_map<u64, u32> m_constants;
    Recipe m_made;
    std::vector<u32> m_numbers;

    // Everything the node stands on is before it in the graph, so one way back over the nodes finds all of it.
    void count()
    {
        for (Node node = Node(m_graph.codes().size()); node--;)
        {
            const Code& code = m_graph[node];
            if (!m_uses[node] && !code.impure)
                continue;
            const auto use = [&](const Node of) { ++m_uses[behind(m_graph, of)]; };
            if (code.op == Op::Call)
            {
                for (const Node argument : m_graph.arguments_of(code))
                    use(argument);
                continue;
            }
            if (code.op == Op::Answer)
            {
                ++m_uses[code.a];
                continue;
            }
            const u32 operands = operands_of(code.op);
            if (operands > 0)
                use(code.a);
            if (operands > 1)
                use(code.b);
            if (operands > 2)
                use(code.c);
        }
    }

    bool is_lone_product(const Node node) const { return m_graph[node].op == Op::Multiply && m_uses[node] == 1; }

    u32 put(const Step& step)
    {
        m_made.steps.push_back(step);
        return u32(m_made.steps.size() - 1);
    }

    u32 constant(const Code& code)
    {
        const u64 key = u64(is_built_in(code.kind, code.a)) << 32 | code.a;
        const auto [found, is_new] = m_constants.try_emplace(key, u32(m_numbers.size()));
        if (is_new)
        {
            const bool is_in = is_built_in(code.kind, code.a);
            m_numbers.push_back(code.a);
            m_made.built_in.push_back(is_in);
            m_made.numbers.push_back(is_in ? code.a : 0);
        }
        return found->second;
    }

    u32 at(const Node node) const { return m_place[behind(m_graph, node)]; }

    u32 step_of(const Node node)
    {
        const Code& code = m_graph[node];
        switch (code.op)
        {
        case Op::Constant: return put({code.op, code.kind, 0, constant(code), 0, 0});
        case Op::Input:
        case Op::Attribute: return put({code.op, code.kind, 0, code.a, code.b, 0});
        case Op::Lane: return put({code.op, code.kind, 0, 0, 0, 0});
        case Op::Call:
        {
            const u32 first = u32(m_made.arguments.size());
            for (const Node argument : m_graph.arguments_of(code))
                m_made.arguments.push_back(at(argument));
            return put({code.op, code.kind, 0, first, code.b, code.c});
        }
        case Op::Answer: return put({code.op, code.kind, u16(code.b), m_place[code.a], 0, 0});
        case Op::ShiftLeft:
        case Op::ShiftRight:
        case Op::ShiftRightSigned: return put({code.op, code.kind, u16(code.b), at(code.a), 0, 0});
        case Op::Add:
        case Op::Subtract:
        {
            // a * b + c in one step, rounded once.
            const Node left = behind(m_graph, code.a), right = behind(m_graph, code.b);
            const auto fused = [&](const Op op, const Node product, const Node other) {
                const Code& factors = m_graph[product];
                return put({op, Kind::Float, 0, at(factors.a), at(factors.b), at(other)});
            };
            if (m_folded[right])
                return fused(code.op == Op::Add ? Op::MultiplyAdd : Op::SubtractMultiply, right, left);
            if (m_folded[left])
                return fused(code.op == Op::Add ? Op::MultiplyAdd : Op::MultiplySubtract, left, right);
            break;
        }
        default: break;
        }
        const u32 operands = operands_of(code.op);
        return put({code.op, code.kind, 0, at(code.a), operands > 1 ? at(code.b) : 0, operands > 2 ? at(code.c) : 0});
    }

    void fold_products()
    {
        for (Node node = 0; node < m_graph.codes().size(); ++node)
        {
            const Code& code = m_graph[node];
            if (!m_uses[node] || (code.op != Op::Add && code.op != Op::Subtract))
                continue;
            const Node left = behind(m_graph, code.a), right = behind(m_graph, code.b);
            if (is_lone_product(right))
                m_folded[right] = true;
            else if (is_lone_product(left))
                m_folded[left] = true;
        }
    }

    // An attribute another one is written from is read before it is written over; two that change places go by a copy.
    void order_writes()
    {
        std::vector<Program::Write> waiting = std::move(m_made.writes);
        const auto source = [&](const Program::Write& write) {
            const Step& step = m_made.steps[write.step];
            return step.op == Op::Attribute ? step.a : no_node;
        };
        std::erase_if(waiting, [&](const Program::Write& write) { return source(write) == write.slot; });
        while (!waiting.empty())
        {
            const size_t left = waiting.size();
            for (size_t i = 0; i < waiting.size();)
            {
                const u32 slot = waiting[i].slot;
                if (std::ranges::any_of(waiting, [&](const Program::Write& other) { return source(other) == slot; }))
                    ++i;
                else
                {
                    m_made.writes.push_back(waiting[i]);
                    waiting.erase(waiting.begin() + ptrdiff_t(i));
                }
            }
            if (waiting.size() == left)
                waiting.front().step = put({Op::AsFloat, Kind::Float, 0, waiting.front().step, 0, 0});
        }
    }

    void name_shape()
    {
        u64 h = 0xcbf29ce484222325ull ^ u64(m_made.apart);
        const auto mix = [&h](const u64 value) {
            h = (h ^ value) * 0x9e3779b97f4a7c15ull;
            h ^= h >> 29;
        };
        for (const Step& step : m_made.steps)
        {
            mix(u64(step.op) | u64(step.kind) << 8 | u64(step.by) << 16 | u64(step.a) << 32);
            mix(u64(step.b) | u64(step.c) << 32);
        }
        for (const u32 argument : m_made.arguments)
            mix(argument);
        for (const auto& [slot, step] : m_made.writes)
            mix(u64(slot) << 32 | step);
        for (size_t i = 0; i < m_made.numbers.size(); ++i)
            mix(m_made.built_in[i] ? u64(m_made.numbers[i]) | 1ull << 32 : 1ull << 33);
        mix(m_made.alive);
        m_made.shape = h;
    }

public:
    explicit Assembler(const Graph& graph)
        : m_graph(graph), m_uses(graph.codes().size()), m_place(graph.codes().size(), no_node), m_folded(graph.codes().size())
    {}

    Program make(const std::span<const Output> outputs, const Node alive, const bool apart)
    {
        for (const Output& output : outputs)
            ++m_uses[behind(m_graph, output.value)];
        const bool some_die = alive != no_node && !(m_graph.is_constant(alive) && m_graph.truth_of(alive));
        if (some_die)
            ++m_uses[behind(m_graph, alive)];
        count();
        fold_products();
        for (Node node = 0; node < m_graph.codes().size(); ++node)
        {
            const Code& code = m_graph[node];
            if ((m_uses[node] || code.impure) && !m_folded[node] && code.op != Op::AsInt && code.op != Op::AsFloat)
                m_place[node] = step_of(node);
        }
        for (const Output& output : outputs)
            m_made.writes.push_back({output.slot, at(output.value)});
        m_made.apart = apart;
        if (!apart)
            order_writes();
        if (some_die)
            m_made.alive = at(alive);
        name_shape();
        return {std::move(m_made), std::move(m_numbers)};
    }
};
} // namespace

namespace
{
// Recipes by their shapes, for as long as somebody has them.
std::shared_ptr<const Recipe> share(Recipe recipe)
{
    static std::mutex lock;
    static std::unordered_multimap<u64, std::weak_ptr<const Recipe>> all;
    static size_t enough = 1024;
    const std::scoped_lock hold(lock);
    const auto [begin, end] = all.equal_range(recipe.shape);
    for (auto known = begin; known != end; ++known)
        if (auto there = known->second.lock(); there && *there == recipe)
            return there;
    if (all.size() >= enough)
    {
        std::erase_if(all, [](const auto& known) { return known.second.expired(); });
        enough = std::max<size_t>(1024, all.size() * 2);
    }
    recipe.steps.shrink_to_fit();
    const u64 shape = recipe.shape;
    auto made = std::make_shared<const Recipe>(std::move(recipe));
    all.emplace(shape, made);
    return made;
}
} // namespace

Program::Program()
{
    static const auto nothing = std::make_shared<const Recipe>();
    recipe = nothing;
}

Program::Program(Recipe recipe_, std::vector<u32> constants_) : recipe(share(std::move(recipe_))), constants(std::move(constants_)) { constants.shrink_to_fit(); }

std::vector<u32> count_uses(const Program& program)
{
    std::vector<u32> uses(program->steps.size());
    for (const Step& step : program->steps)
    {
        const u32 operands = operands_of(step.op);
        if (operands > 0)
            ++uses[step.a];
        if (operands > 1)
            ++uses[step.b];
        if (operands > 2)
            ++uses[step.c];
        if (step.op == Op::Answer)
            ++uses[step.a];
    }
    for (const u32 argument : program->arguments)
        ++uses[argument];
    for (const Program::Write& write : program->writes)
        ++uses[write.step];
    if (program->alive != no_node)
        ++uses[program->alive];
    return uses;
}

Program assemble(const Graph& graph, const std::span<const Output> outputs, const Node alive, const bool apart)
{
    return Assembler(graph).make(outputs, alive, apart);
}
} // namespace effects

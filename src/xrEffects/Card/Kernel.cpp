// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Kernel.h"
#include "Module.h"

#include "xrEffects/Play/Show.h"
#include "xrEffects/Play/Troupe.h"
#include "xrEffects/Program/Functions.h"

#include "xrCore/Tuning.h"

#include <algorithm>
#include <bit>
#include <functional>
#include <map>
#include <optional>
#include <ranges>

namespace effects::card
{
namespace
{
// configs\engine\effects.ltx
struct KernelRules
{
    float ray_pixels, ray_steps, ray_thickness, ray_slack, ray_slack_depth;
    u32 most_met, most_met_of_row, most_of_number;

    void Read(const Tuning::Section& in)
    {
        in(ray_pixels, "ray_pixels", 1.f);
        in(ray_steps, "ray_steps", 1.f);
        in(ray_thickness, "ray_thickness");
        in(ray_slack, "ray_slack");
        in(ray_slack_depth, "ray_slack_depth", 1.f);
        in(most_met, "most_met", 1);
        in(most_met_of_row, "most_met_of_row", 1);
        in(most_of_number, "most_of_number", 1);
    }
};
const Tuning::Table<KernelRules> g_kernels{"engine_effects_card_kernels"};

// Of the renderer's registers (gvk_shader.h): t0 and u0.
constexpr u32 read_binding = 16, sampler_binding = 48, write_binding = 64;
constexpr u32 decoration_block = 2, decoration_array_stride = 6, decoration_non_writable = 24, decoration_binding = 33, decoration_set = 34,
              decoration_offset = 35;
constexpr u32 built_in_group = 26, built_in_lane = 29;
constexpr u32 scope_device = 1, scope_group = 2, scope_wave = 3;
constexpr u32 capability_wave = 61, capability_wave_arithmetic = 63;
constexpr u32 reduce = 0;
// Acquire and release, of the buffers and of the group's own memory.
constexpr u32 all_memory = 0x8 | 0x40 | 0x100;

template <typename T>
constexpr u32 word_of(const size_t offset, const u32 part = 0) { return u32(offset / 4) + part; }
#define WORD(type, member) word_of<type>(offsetof(type, member))

// Whether those a stage meets are found by where they are.
bool is_by_place(const Effect& effect, const Stage& stage)
{
    return stage.meets == Stage::Meets::Near && stage.within > 0 && effect.emitters[stage.of].place[0].slot != no_slot;
}

// What stands in a row of those a stage meets, slots of their particles: first what they are found by.
std::vector<u32> slots_of_row(const Effect& effect, const Stage& stage)
{
    const Emitter& of = effect.emitters[stage.of];
    std::vector<u32> slots;
    if (stage.meets == Stage::Meets::Linked)
        slots.push_back(of.told.id);
    else if (is_by_place(effect, stage))
        for (const Kept& axis : of.place)
            slots.push_back(axis.slot);
    for (const Stage::Told& told : stage.others)
        for (u32 i = 0; i < told.width; ++i)
            if (!std::ranges::contains(slots, told.from + i))
                slots.push_back(told.from + i);
    return slots;
}

class Writer
{
    Module m;
    const Effect& m_effect;
    const Emitter& m_emitter;
    std::map<u32, CellColumns> m_columns; // of the grids that are read
    u32 m_number = 0;                // of the emitter
    std::optional<u32> m_stage;      // whose kernel this is
    std::vector<Listener> m_listeners;
    std::array<Id, reads> m_reads{};
    std::array<Id, writes> m_writes{};
    std::array<Id, u32(pictures_end) - u32(reads)> m_pictures{};
    Id m_read_type, m_write_type, m_pass, m_sampler;
    Id m_lane, m_group;
    Id m_record; // of the order or the look, its first word

    // -------------------------------------------------------------------------------------------------------- Buffers

    Id buffer_type(const bool read_only)
    {
        Id& made = read_only ? m_read_type : m_write_type;
        if (made)
            return made;
        const Id array = m.new_type(Do::TypeRuntimeArray, {m.word});
        m.decorate(array, {decoration_array_stride, 4});
        made = m.new_type(Do::TypeStruct, {array});
        m.decorate(made, {decoration_block});
        m.decorate_member(made, 0, {decoration_offset, 0});
        if (read_only)
            m.decorate_member(made, 0, {decoration_non_writable});
        return made;
    }
    Id buffer(Id& made, const bool read_only, const u32 binding)
    {
        if (!made)
        {
            made = m.global(Storage::StorageBuffer, buffer_type(read_only));
            m.decorate(made, {decoration_set, 0});
            m.decorate(made, {decoration_binding, binding});
        }
        return made;
    }
    Id cell(const Id buffer, const Id at) { return m.op(Do::AccessChain, m.pointer(Storage::StorageBuffer, m.word), {buffer, m.bits(0), at}); }
    Id cell(const Read of, const Id at) { return cell(buffer(m_reads[of], true, read_binding + of), at); }
    Id cell(const Write of, const Id at) { return cell(buffer(m_writes[of], false, write_binding + of), at); }
    template <typename Of>
    Id get(const Of of, const Id at) { return m.load(m.word, cell(of, at)); }
    void put(const Write to, const Id at, const Id value) { m.store(cell(to, at), value); }

    // Of the constants of the dispatch.
    Id of_pass(const u32 word)
    {
        if (!m_pass)
        {
            constexpr u32 words = sizeof(Pass) / sizeof(u32);
            const Id array = m.new_type(Do::TypeArray, {m.type(Do::TypeVector, {m.word, 4}), m.bits(words / 4)});
            m.decorate(array, {decoration_array_stride, 16});
            const Id type = m.new_type(Do::TypeStruct, {array});
            m.decorate(type, {decoration_block});
            m.decorate_member(type, 0, {decoration_offset, 0});
            m_pass = m.global(Storage::Uniform, type);
            m.decorate(m_pass, {decoration_set, 0});
            m.decorate(m_pass, {decoration_binding, 0});
        }
        return m.load(m.word, m.op(Do::AccessChain, m.pointer(Storage::Uniform, m.word), {m_pass, m.bits(0), m.bits(word / 4), m.bits(word % 4)}));
    }

    Id add(const Id a, const Id b) { return m.op(Do::IAdd, m.word, {a, b}); }
    Id add(const Id a, const u32 b) { return b ? add(a, m.bits(b)) : a; }
    Id subtract(const Id a, const Id b) { return m.op(Do::ISub, m.word, {a, b}); }
    Id times(const Id a, const u32 b) { return m.op(Do::IMul, m.word, {a, m.bits(b)}); }
    Id least(const Id a, const Id b) { return m.math(Math::UMin, m.word, {a, b}); }
    Id below(const Id a, const Id b) { return m.op(Do::ULessThan, m.truth, {a, b}); }
    Id both(const Id a, const Id b) { return m.op(Do::LogicalAnd, m.truth, {a, b}); }
    Id is(const Id a, const u32 b) { return m.op(Do::IEqual, m.truth, {a, m.bits(b)}); }
    Id is_not(const Id a, const u32 b) { return m.op(Do::INotEqual, m.truth, {a, m.bits(b)}); }
    Id choose(const Id type, const Id condition, const Id yes, const Id no) { return m.op(Do::Select, type, {condition, yes, no}); }
    Id as_number(const Id word) { return m.op(Do::Bitcast, m.number, {word}); }
    Id as_word(const Id number) { return m.op(Do::Bitcast, m.word, {number}); }

    // Answers what was there before.
    Id atomic(const Do what, const Write of, const Id at, const Id value)
    {
        return m.op(what, m.word, {cell(of, at), m.bits(scope_device), m.bits(0), value});
    }
    void wait() { m.run(Do::ControlBarrier, {m.bits(scope_group), m.bits(scope_group), m.bits(all_memory)}); }
    Id shared(const Id type) { return m.global(Storage::Workgroup, type, m.null(type)); }

    Id of_record(const Read buffer, const u32 word) { return get(buffer, add(m_record, word)); }

    // Who of the group a truth holds for. After it everybody knows all of them.
    struct Marks
    {
        Id words, count, rank;
    };
    Id shared_marks() { return shared(m.type(Do::TypeArray, {m.word, m.bits(2)})); }
    Id mark_cell(const Id marks, const Id which) { return m.op(Do::AccessChain, m.pointer(Storage::Workgroup, m.word), {marks, which}); }
    void mark(const Id marks, const Id truth)
    {
        m.when(truth, [&] {
            const Id half = m.op(Do::ShiftRightLogical, m.word, {m_lane, m.bits(5)});
            const Id bit = m.op(Do::ShiftLeftLogical, m.word, {m.bits(1), m.op(Do::BitwiseAnd, m.word, {m_lane, m.bits(31)})});
            m.op(Do::AtomicOr, m.word, {mark_cell(marks, half), m.bits(scope_group), m.bits(0), bit});
        });
    }
    Marks count(const Id marks)
    {
        const Id low = m.load(m.word, mark_cell(marks, m.bits(0))), high = m.load(m.word, mark_cell(marks, m.bits(1)));
        const Id bit = m.op(Do::ShiftLeftLogical, m.word, {m.bits(1), m.op(Do::BitwiseAnd, m.word, {m_lane, m.bits(31)})});
        const Id before = subtract(bit, m.bits(1));
        const Id in_low = below(m_lane, m.bits(32));
        const auto ones = [&](const Id word) { return m.op(Do::BitCount, m.word, {word}); };
        const Id lows = ones(low);
        const Id rank = choose(m.word, in_low, ones(m.op(Do::BitwiseAnd, m.word, {low, before})),
            add(lows, ones(m.op(Do::BitwiseAnd, m.word, {high, before}))));
        return {marks, add(lows, ones(high)), rank};
    }

    // -------------------------------------------------------------------------------------------------------- Programs

    struct Result
    {
        std::vector<Id> slots; // words, none for one that is not written
        Id alive;              // none when all are
    };
    using Column = std::function<Id(u32 slot)>;

    struct PageOf
    {
        Id number, ground, living; // in its crowd, its first word, who lives in it
    };

    // The numbers of a step under each of the names its bits may have.
    struct Number
    {
        Id word, number, truth;
    };

    // `told` answers what is not to be read of the instance.
    Result act(const Program& program, const u32 slots, const Id numbers, const Id constants, const Column& attribute, const bool tells = false,
        const Column& told = {})
    {
        std::vector<Number> made(program->steps.size());
        std::map<u32, std::vector<Id>> answers; // words, by the step of the question
        const auto word = [&](const u32 step) {
            Number& it = made[step];
            if (!it.word)
                it.word = it.number ? as_word(it.number) : choose(m.word, it.truth, m.bits(~0u), m.bits(0));
            return it.word;
        };
        const auto number = [&](const u32 step) {
            Number& it = made[step];
            return it.number ? it.number : it.number = as_number(word(step));
        };
        const auto truth = [&](const u32 step) {
            Number& it = made[step];
            return it.truth ? it.truth : it.truth = is_not(word(step), 0);
        };
        const auto form = [&](const u32 step, const Kind kind) {
            return kind == Kind::Float ? number(step) : kind == Kind::Int ? word(step) : truth(step);
        };
        const auto type_of = [&](const Kind kind) { return kind == Kind::Float ? m.number : kind == Kind::Int ? m.word : m.truth; };

        for (u32 i = 0; i < program->steps.size(); ++i)
        {
            const Step& step = program->steps[i];
            Number& it = made[i];
            const auto floats = [&](const Do what) { it.number = m.op(what, m.number, {number(step.a), number(step.b)}); };
            const auto compared = [&](const Do what) { it.truth = m.op(what, m.truth, {number(step.a), number(step.b)}); };
            const auto wholes = [&](const Do what) { it.word = m.op(what, m.word, {word(step.a), word(step.b)}); };
            const auto shifted = [&](const Do what) { it.word = m.op(what, m.word, {word(step.a), m.bits(step.by)}); };
            const auto function = [&](const Math what) { it.number = m.math(what, m.number, {number(step.a)}); };
            const auto logic = [&](const Do of_truths, const Do of_words) {
                if (step.kind == Kind::Truth)
                    it.truth = m.op(of_truths, m.truth, {truth(step.a), truth(step.b)});
                else
                    it.word = m.op(of_words, m.word, {word(step.a), word(step.b)});
            };
            switch (step.op)
            {
            case Op::Constant:
                if (program->built_in[step.a])
                {
                    const u32 bits = program.constants[step.a];
                    if (step.kind == Kind::Float)
                        it.number = m.real(std::bit_cast<float>(bits));
                    else if (step.kind == Kind::Truth)
                        it.truth = m.yes_or_no(bits != 0);
                    else
                        it.word = m.bits(bits);
                }
                else
                    it.word = get(Tables, add(constants, step.a));
                break;
            case Op::Input:
                if (told)
                    it.word = told(step.a);
                if (!it.word)
                    it.word = get(Words, add(numbers, step.a));
                break;
            case Op::Attribute: it.word = attribute(step.a); break;
            case Op::Lane: it.word = m_lane; break;
            case Op::Add: floats(Do::FAdd); break;
            case Op::Subtract: floats(Do::FSub); break;
            case Op::Multiply: floats(Do::FMul); break;
            case Op::Divide: floats(Do::FDiv); break;
            case Op::MultiplyAdd:
                it.number = m.op(Do::FAdd, m.number, {m.op(Do::FMul, m.number, {number(step.a), number(step.b)}), number(step.c)});
                break;
            case Op::MultiplySubtract:
                it.number = m.op(Do::FSub, m.number, {m.op(Do::FMul, m.number, {number(step.a), number(step.b)}), number(step.c)});
                break;
            case Op::SubtractMultiply:
                it.number = m.op(Do::FSub, m.number, {number(step.c), m.op(Do::FMul, m.number, {number(step.a), number(step.b)})});
                break;
            case Op::Smaller: it.number = m.math(Math::FMin, m.number, {number(step.a), number(step.b)}); break;
            case Op::Larger: it.number = m.math(Math::FMax, m.number, {number(step.a), number(step.b)}); break;
            case Op::Root: function(Math::Sqrt); break;
            case Op::Floor: function(Math::Floor); break;
            case Op::Less: compared(Do::FOrdLessThan); break;
            case Op::LessEqual: compared(Do::FOrdLessThanEqual); break;
            case Op::Equal: compared(Do::FOrdEqual); break;
            case Op::IntAdd: wholes(Do::IAdd); break;
            case Op::IntSubtract: wholes(Do::ISub); break;
            case Op::IntMultiply: wholes(Do::IMul); break;
            case Op::IntSmaller: it.word = m.math(Math::SMin, m.word, {word(step.a), word(step.b)}); break;
            case Op::IntLarger: it.word = m.math(Math::SMax, m.word, {word(step.a), word(step.b)}); break;
            case Op::IntLess: it.truth = m.op(Do::SLessThan, m.truth, {word(step.a), word(step.b)}); break;
            case Op::IntEqual: it.truth = m.op(Do::IEqual, m.truth, {word(step.a), word(step.b)}); break;
            case Op::And: logic(Do::LogicalAnd, Do::BitwiseAnd); break;
            case Op::Or: logic(Do::LogicalOr, Do::BitwiseOr); break;
            case Op::Xor: logic(Do::LogicalNotEqual, Do::BitwiseXor); break;
            case Op::Without:
                if (step.kind == Kind::Truth)
                    it.truth = both(truth(step.a), m.op(Do::LogicalNot, m.truth, {truth(step.b)}));
                else
                    it.word = m.op(Do::BitwiseAnd, m.word, {word(step.a), m.op(Do::Not, m.word, {word(step.b)})});
                break;
            case Op::ShiftLeft: shifted(Do::ShiftLeftLogical); break;
            case Op::ShiftRight: shifted(Do::ShiftRightLogical); break;
            case Op::ShiftRightSigned: shifted(Do::ShiftRightArithmetic); break;
            case Op::ToInt: it.word = m.op(Do::Bitcast, m.word, {m.op(Do::ConvertFToS, m.type(Do::TypeInt, {32, 1}), {number(step.a)})}); break;
            case Op::ToFloat: it.number = m.op(Do::ConvertSToF, m.number, {m.op(Do::Bitcast, m.type(Do::TypeInt, {32, 1}), {word(step.a)})}); break;
            case Op::AsInt:
            case Op::AsFloat: it.word = word(step.a); break;
            case Op::Choose:
            {
                const Id chosen = choose(type_of(step.kind), truth(step.a), form(step.b, step.kind), form(step.c, step.kind));
                (step.kind == Kind::Float ? it.number : step.kind == Kind::Int ? it.word : it.truth) = chosen;
                break;
            }
            case Op::Table: it.word = get(Tables, word(step.a)); break;
            case Op::Sine: function(Math::Sin); break;
            case Op::Cosine: function(Math::Cos); break;
            case Op::Power2: function(Math::Exp2); break;
            case Op::Logarithm2: function(Math::Log2); break;
            case Op::ArcTangent2: it.number = m.math(Math::Atan2, m.number, {number(step.a), number(step.b)}); break;
            case Op::ArcSine: function(Math::Asin); break;
            case Op::ArcCosine: function(Math::Acos); break;
            case Op::Call:
            {
                const std::span<const u32> arguments(program->arguments.data() + step.a, step.b);
                if (step.c == world_cells || step.c == world_beside || step.c == world_sample || step.c == world_pour)
                {
                    const CellsOf cells{program.argument_of(step, cells_grid), program.argument_of(step, cells_slot), program.argument_of(step, cells_width),
                        Grid::Edge(program.argument_of(step, cells_edge)), numbers};
                    const auto place = [&](const u32 axis) { return arguments[1 + cells_place + axis]; };
                    if (step.c == world_beside)
                        answers[i] = cells_beside(cells, word(arguments[1 + cells_first]),
                            {program.argument_of(step, cells_away), program.argument_of(step, cells_away + 1), program.argument_of(step, cells_away + 2)});
                    else if (step.c == world_cells)
                        answers[i] = cells_at(cells, {word(place(0)), word(place(1)), word(place(2))});
                    else
                    {
                        const Point at{number(place(0)), number(place(1)), number(place(2))};
                        static_assert(cells_poured == cells_held);
                        std::vector<Id> amounts;
                        for (const u32 argument : arguments.subspan(1 + cells_poured))
                            amounts.push_back(number(argument));
                        if (step.c == world_sample)
                            answers[i] = amounts.empty() ? cells_round(cells, at) : held_round(cells, at, std::move(amounts));
                        else
                            pour(cells, truth(arguments[0]), at, amounts);
                    }
                }
                else if (step.c != world_event)
                {
                    std::vector<Id> given;
                    for (const u32 argument : arguments.subspan(1))
                        given.push_back(number(argument));
                    answers[i] = ask(world_function(step.c).name, truth(arguments[0]), given, numbers);
                }
                else if (tells)
                {
                    std::vector<Id> row;
                    for (const u32 argument : arguments.subspan(2))
                        row.push_back(word(argument));
                    const Step& which = program->steps[arguments[1]];
                    tell(truth(arguments[0]), which.op == Op::Constant ? program.constants[which.a] : 0, row);
                }
                break;
            }
            case Op::Answer: it.word = answers.at(step.a)[step.by]; break;
            }
        }
        Result result;
        result.slots.resize(slots);
        for (const Program::Write& write : program->writes)
            result.slots[write.slot] = word(write.step);
        if (program->alive != no_node)
            result.alive = truth(program->alive);
        return result;
    }

    // ------------------------------------------------------------------------------------------------------ The world

    using Point = std::array<Id, 3>;

    Id sum(const Id a, const Id b) { return m.op(Do::FAdd, m.number, {a, b}); }
    Id difference(const Id a, const Id b) { return m.op(Do::FSub, m.number, {a, b}); }
    Id product(const Id a, const Id b) { return m.op(Do::FMul, m.number, {a, b}); }
    Id quotient(const Id a, const Id b) { return m.op(Do::FDiv, m.number, {a, b}); }
    Id greater(const Id a, const Id b) { return m.math(Math::FMax, m.number, {a, b}); }
    Id between(const Id a, const float least, const float most) { return m.math(Math::FMin, m.number, {greater(a, m.real(least)), m.real(most)}); }
    Id is_less(const Id a, const Id b) { return m.op(Do::FOrdLessThan, m.truth, {a, b}); }
    Id size_of(const Id a) { return m.math(Math::FAbs, m.number, {a}); }
    Id on_the_way(const Id from, const Id to, const Id share) { return sum(from, product(difference(to, from), share)); }
    Id number_of_pass(const u32 word) { return as_number(of_pass(word)); }

    Id picture(const Picture which)
    {
        const bool is_volume = which == Air;
        const Id type = m.type(Do::TypeImage, {m.number, is_volume ? 2u : 1u, 0, 0, 0, 1, 0});
        Id& made = m_pictures[u32(which) - u32(reads)];
        if (!made)
        {
            made = m.global(Storage::UniformConstant, type);
            m.decorate(made, {decoration_set, 0});
            m.decorate(made, {decoration_binding, read_binding + which});
        }
        return m.load(type, made);
    }
    Id numbers_4() { return m.type(Do::TypeVector, {m.number, 4}); }
    Id part(const Id of, const u32 which) { return m.op(Do::CompositeExtract, m.number, {of, which}); }

    Point in_view(const std::span<const Id> place)
    {
        Point its;
        for (u32 row = 0; row < 3; ++row)
        {
            its[row] = number_of_pass(WORD(Pass, view) + row * 4 + 3);
            for (u32 axis = 0; axis < 3; ++axis)
                its[row] = sum(its[row], product(place[axis], number_of_pass(WORD(Pass, view) + row * 4 + axis)));
        }
        return its;
    }
    // The point's place in the scene's picture, in pixels.
    std::array<Id, 2> pixel_of(const Point& point)
    {
        const Id depth = greater(point[2], m.real(0.05f));
        std::array<Id, 2> at;
        for (u32 axis = 0; axis < 2; ++axis)
            at[axis] = product(sum(product(quotient(point[axis], depth), number_of_pass(WORD(Pass, project) + axis)), number_of_pass(WORD(Pass, project) + 2 + axis)),
                number_of_pass(WORD(Pass, size) + axis));
        return at;
    }
    Id scene_at(const std::array<Id, 2>& pixel)
    {
        const Id whole = m.type(Do::TypeInt, {32, 1});
        const auto cell = [&](const u32 axis) { return m.op(Do::ConvertFToS, whole, {pixel[axis]}); };
        const Id place = m.op(Do::CompositeConstruct, m.type(Do::TypeVector, {whole, 2}), {cell(0), cell(1)});
        constexpr u32 with_level = 2;
        return m.op(Do::ImageFetch, numbers_4(), {picture(Scene), place, with_level, m.bits(0)});
    }
    // How far the point is behind what is seen there; out of the picture nothing is known, which is as if it were far behind.
    Id behind_scene(const Point& point)
    {
        const std::array<Id, 2> pixel = pixel_of(point);
        const Id depth = part(scene_at(pixel), 2);
        Id is_known = is_less(m.real(0.05f), point[2]);
        for (u32 axis = 0; axis < 2; ++axis)
            is_known = both(is_known, both(m.op(Do::FOrdLessThanEqual, m.truth, {m.real(0), pixel[axis]}), is_less(pixel[axis], number_of_pass(WORD(Pass, size) + axis))));
        const Id sky = m.op(Do::FOrdLessThanEqual, m.truth, {depth, m.real(0)});
        return choose(m.number, is_known, choose(m.number, sky, m.real(-1e6f), difference(point[2], depth)), m.real(1e6f));
    }

    // From one point to another against what the last frame has shown: the way passes from before a surface to behind it, and not
    // so far behind that it may be past the thing. A long way is looked at more often.
    std::vector<Id> ray(const Id asked, const std::span<const Id> given)
    {
        const Id found = m.variable(m.truth), share = m.variable(m.number), before = m.variable(m.number);
        Point normal;
        for (Id& axis : normal)
            m.store(axis = m.variable(m.number), m.real(0));
        m.store(found, m.yes_or_no(false));
        m.store(share, m.real(1));
        const Id has_scene = is_less(m.real(0), number_of_pass(WORD(Pass, size)));
        m.when(both(asked, has_scene), [&] {
            const Point from = in_view(given.subspan(0, 3)), to = in_view(given.subspan(3, 3));
            const auto at = [&](const Id part_of_way) {
                Point point;
                for (u32 axis = 0; axis < 3; ++axis)
                    point[axis] = on_the_way(from[axis], to[axis], part_of_way);
                return point;
            };
            const KernelRules& rules = *g_kernels;
            const std::array<Id, 2> first = pixel_of(from), last = pixel_of(to);
            const Id length = greater(size_of(difference(first[0], last[0])), size_of(difference(first[1], last[1])));
            const Id steps = m.math(Math::Floor, m.number, {between(sum(product(length, m.real(1 / rules.ray_pixels)), m.real(1)), 1, rules.ray_steps)});
            const Id thickness = sum(m.real(rules.ray_thickness), quotient(size_of(difference(to[2], from[2])), steps));
            m.store(before, behind_scene(from));
            m.repeat(m.op(Do::ConvertFToU, m.word, {steps}), [&](const Id i) {
                m.when(m.op(Do::LogicalNot, m.truth, {m.load(m.truth, found)}), [&] {
                    const Id done = m.op(Do::ConvertUToF, m.number, {i});
                    const Point point = at(quotient(sum(done, m.real(1)), steps));
                    const Id last_behind = m.load(m.number, before), behind = behind_scene(point);
                    // What lies on a surface is now a little before it, now a little behind: as fine as the picture's depth is.
                    const Id slack = sum(m.real(rules.ray_slack), product(size_of(point[2]), m.real(1 / rules.ray_slack_depth)));
                    const Id passes = both(both(m.op(Do::FOrdLessThanEqual, m.truth, {last_behind, slack}), is_less(m.real(0), behind)), is_less(behind, thickness));
                    m.when(passes, [&] {
                        m.store(found, m.yes_or_no(true));
                        const Id within = between(quotient(m.op(Do::FNegate, m.number, {last_behind}), greater(difference(behind, last_behind), m.real(1e-6f))), 0, 1);
                        m.store(share, quotient(sum(done, within), steps));
                    });
                    m.store(before, behind);
                });
            });
            m.when(m.load(m.truth, found), [&] {
                // The octahedron unfolds (gbuffer_pack.h), and the normal goes back into the world.
                const Id seen = scene_at(pixel_of(at(m.load(m.number, share))));
                const std::array<Id, 2> flat{part(seen, 0), part(seen, 1)};
                Point its;
                its[2] = difference(sum(size_of(flat[0]), size_of(flat[1])), m.real(1));
                const Id fold = between(its[2], 0, 1);
                for (u32 axis = 0; axis < 2; ++axis)
                    its[axis] = choose(m.number, is_less(flat[axis], m.real(0)), sum(flat[axis], fold), difference(flat[axis], fold));
                const Id square = sum(sum(product(its[0], its[0]), product(its[1], its[1])), product(its[2], its[2]));
                const Id size = m.math(Math::Sqrt, m.number, {greater(square, m.real(1e-12f))});
                for (u32 axis = 0; axis < 3; ++axis)
                {
                    Id world = m.real(0);
                    for (u32 row = 0; row < 3; ++row)
                        world = sum(world, product(its[row], number_of_pass(WORD(Pass, view) + row * 4 + axis)));
                    m.store(normal[axis], quotient(world, size));
                }
            });
        });
        const Id its_share = m.load(m.number, share);
        std::vector<Id> answers{choose(m.word, m.load(m.truth, found), m.bits(~0u), m.bits(0)), as_word(its_share)};
        for (u32 axis = 0; axis < 3; ++axis)
            answers.push_back(as_word(on_the_way(given[axis], given[axis + 3], its_share)));
        for (const Id axis : normal)
            answers.push_back(as_word(m.load(m.number, axis)));
        answers.push_back(m.bits(0)); // what it is made of the picture does not tell
        return answers;
    }

    // Of the volume round the camera, as da_wind_air.h reads it.
    Point stir(const Id asked, const std::span<const Id> place)
    {
        std::array<Id, 3> away;
        for (u32 axis = 0; axis < 3; ++axis)
            away[axis] = size_of(difference(place[axis], number_of_pass(WORD(Pass, air) + axis)));
        const Id inside = product(between(product(difference(m.real(59), greater(away[0], away[2])), m.real(0.1f)), 0, 1),
            between(product(difference(m.real(27), away[1]), m.real(0.2f)), 0, 1));
        Point way;
        for (Id& axis : way)
            m.store(axis = m.variable(m.number), m.real(0));
        const Id moves = is_less(m.real(0.5f), number_of_pass(WORD(Pass, air) + 3));
        m.when(both(asked, both(moves, is_less(m.real(0), inside))), [&] {
            const Id sampler = m.type(Do::TypeSampler, {});
            if (!m_sampler)
            {
                m_sampler = m.global(Storage::UniformConstant, sampler);
                m.decorate(m_sampler, {decoration_set, 0});
                m.decorate(m_sampler, {decoration_binding, sampler_binding});
            }
            const Id volume = m.type(Do::TypeImage, {m.number, 2, 0, 0, 0, 1, 0});
            const Id image = picture(Air);
            const Id with_sampler = m.op(Do::SampledImage, m.type(Do::TypeSampledImage, {volume}), {image, m.load(sampler, m_sampler)});
            const Id at = m.op(Do::CompositeConstruct, m.type(Do::TypeVector, {m.number, 3}),
                {product(place[0], m.real(1 / 128.f)), product(place[1], m.real(1 / 64.f)), product(place[2], m.real(1 / 128.f))});
            constexpr u32 with_level = 2;
            const Id moved = m.op(Do::ImageSampleExplicitLod, numbers_4(), {with_sampler, at, with_level, m.real(0)});
            for (u32 axis = 0; axis < 3; ++axis)
                m.store(way[axis], product(part(moved, axis), inside));
        });
        for (Id& axis : way)
            axis = m.load(m.number, axis);
        return way;
    }

    // The surface of what the effect is on lies behind the numbers of the instance (put_surface).
    std::vector<Id> on_body(const Id pick, const Id numbers)
    {
        const u32 points = m_effect.body_points;
        const Id scaled = between(product(pick, m.real(float(points))), 0, float(points - 1));
        const Id which = add(add(numbers, m_effect.instance.slots), m.op(Do::ConvertFToU, m.word, {scaled}));
        std::vector<Id> answers;
        for (u32 column = 0; column < 9; ++column)
            answers.push_back(get(Words, add(which, column * points)));
        return answers;
    }

    std::vector<Id> ask(const std::string_view name, const Id asked, const std::vector<Id>& given, const Id numbers)
    {
        if (name == "ray")
            return ray(asked, given);
        if (name == "on_body")
            return on_body(given[0], numbers);
        const Point way = stir(asked, std::span(given).first(3));
        if (name == "stir_at")
            return {as_word(way[0]), as_word(way[1]), as_word(way[2])};
        R_ASSERT2(name == "is_stirred", "The video card does not know this function");
        const Id square = sum(sum(product(way[0], way[0]), product(way[1], way[1])), product(way[2], way[2]));
        return {choose(m.word, is_less(m.real(1e-4f), square), m.bits(~0u), m.bits(0))};
    }

    // ---------------------------------------------------------------------------------------------------------- Cells

    struct CellsOf
    {
        u32 grid, slot, width; // of the emitter, the first of the numbers and how many
        Grid::Edge edge;
        Id numbers; // of the instance
    };
    // A cell, or what one of its coordinates gives of its number.
    struct Spot
    {
        Id page, lane;
        Id inside; // none when it is always one
    };

    const Grid& grid_of(const CellsOf& cells) const { return *m_effect.emitters[cells.grid].grid; }
    Id of_row(const u32 grid, const Id numbers, const u32 word) { return get(Words, add(numbers, grid_row(m_effect, grid) + word)); }

    const CellColumns& columns_of_grid(const u32 grid) { return m_columns.try_emplace(grid, m_effect.emitters[grid]).first->second; }
    // A number out of the word it lies in.
    Id out_of_word(const Id word, const u32 half)
    {
        if (!half)
            return word;
        const Id both_halves = m.math(Math::UnpackHalf2x16, m.type(Do::TypeVector, {m.number, 2}), {word});
        return as_word(m.op(Do::CompositeExtract, m.number, {both_halves, half - 1}));
    }
    Id word_of_halves(const Id lower, const Id upper)
    {
        const auto held = [&](const Id word) { return between(as_number(word), -65504.f, 65504.f); };
        return m.math(Math::PackHalf2x16, m.word, {m.op(Do::CompositeConstruct, m.type(Do::TypeVector, {m.number, 2}), {held(lower), held(upper)})});
    }
    // Which of the columns of a number is read; the other one is written by a pass that turns it.
    Id column_of(const u32 grid, const u32 slot, const Id numbers, const bool other = false)
    {
        const Emitter& of = m_effect.emitters[grid];
        const CellColumns::Of& lies = columns_of_grid(grid).of[slot];
        const auto doubled = std::ranges::find(of.grid->doubled, slot);
        if (doubled == of.grid->doubled.end())
            return m.bits(lies.column);
        const u32 place = u32(doubled - of.grid->doubled.begin());
        Id turned = m.op(Do::ShiftRightLogical, m.word, {of_row(grid, numbers, WORD(GridRow, turned)), m.bits(place)});
        // What is known of this tick: the passes of the emitters before this one are over.
        const u32 passed = !m_stage || grid > m_number ? 0 : grid < m_number ? u32(of.stages.size()) : *m_stage;
        if (is_turned(of, place, passed) != other)
            turned = add(turned, 1);
        if (m_stage && grid == m_number && of.stages[*m_stage].repeats > 1 && std::ranges::contains(of.stages[*m_stage].turned, place))
            turned = add(turned, of_record(Orders, WORD(Order, fill)));
        return add(times(m.op(Do::BitwiseAnd, m.word, {turned, m.bits(1)}), lies.other - lies.column), lies.column);
    }
    Id cell_word(const u32 grid, const Id ground, const Id column, const Spot& cell)
    {
        const Id page = add(add(ground, times(cell.page, page_words(columns_of(m_effect.emitters[grid])))), page_head);
        return add(add(page, times(column, page_lanes)), cell.lane);
    }

    // Whether the grid is there, its first word and the columns of what is asked.
    struct Asked
    {
        Id is_there, ground;
        std::vector<Id> columns;
    };
    Asked ask_grid(const CellsOf& cells, const bool doubled = true)
    {
        Asked made;
        made.ground = of_row(cells.grid, cells.numbers, WORD(GridRow, ground));
        made.is_there = is_not(made.ground, no_slot);
        for (u32 i = 0; i < cells.width; ++i)
            made.columns.push_back(doubled ? column_of(cells.grid, cells.slot + i, cells.numbers) : m.bits(columns_of_grid(cells.grid).of[cells.slot + i].column));
        return made;
    }
    // Zeros where there is nothing.
    std::vector<Id> take_spot(const CellsOf& cells, const Asked& asked, const Spot& cell)
    {
        const Id there = cell.inside ? both(asked.is_there, cell.inside) : asked.is_there;
        std::vector<Id> words(4);
        const Id somewhere = choose(m.word, asked.is_there, asked.ground, m.bits(0));
        const std::vector<CellColumns::Of>& lie = columns_of_grid(cells.grid).of;
        Id last;
        for (u32 i = 0; i < cells.width; ++i)
        {
            const CellColumns::Of& lies = lie[cells.slot + i];
            if (!i || lies.partner != cells.slot + i - 1)
                last = choose(m.word, there, get(Ground, cell_word(cells.grid, somewhere, asked.columns[i], cell)), m.bits(0));
            words[i] = out_of_word(last, lies.half);
        }
        return words;
    }

    Id is_within(const Id at, const u32 count) { return below(at, m.bits(count)); } // below zero is a large number
    // Of a whole coordinate.
    Spot part_of(const Grid& grid, const Grid::Edge edge, const u32 axis, Id at)
    {
        const u32 count = grid.cells[axis];
        if (count == 1)
            return {m.bits(0), m.bits(0), edge == Grid::Edge::Nothing ? is(at, 0) : Id{}};
        Spot made;
        if (edge == Grid::Edge::Nothing)
            made.inside = is_within(at, count);
        // The rest of a division of what is below zero is not defined on every card.
        at = edge == Grid::Edge::Wrap ? m.op(Do::UMod, m.word, {add(at, (1u << 30) / count * count), m.bits(count)}) : m.math(Math::SClamp, m.word, {at, m.bits(0), m.bits(count - 1)});
        made.page = times(m.op(Do::ShiftRightLogical, m.word, {at, m.bits(grid.shift[axis])}), grid.page_part(axis, 1u << grid.shift[axis]));
        made.lane = times(m.op(Do::BitwiseAnd, m.word, {at, m.bits((1u << grid.shift[axis]) - 1)}), grid.lane_part(axis, 1));
        return made;
    }
    Spot together(const Spot& a, const Spot& b)
    {
        return {add(a.page, b.page), add(a.lane, b.lane), a.inside && b.inside ? both(a.inside, b.inside) : a.inside ? a.inside : b.inside};
    }

    std::vector<Id> cells_at(const CellsOf& cells, const Point& at)
    {
        const Grid& grid = grid_of(cells);
        return take_spot(cells, ask_grid(cells), together(together(part_of(grid, cells.edge, 0, at[0]), part_of(grid, cells.edge, 1, at[1])), part_of(grid, cells.edge, 2, at[2])));
    }

    // Of the cell so many further along each axis than the one with this number.
    std::vector<Id> cells_beside(const CellsOf& cells, const Id number, const std::array<u32, 3>& away)
    {
        const Grid& grid = grid_of(cells);
        Spot cell{m.op(Do::ShiftRightLogical, m.word, {number, m.bits(std::countr_zero(page_lanes))}), m.op(Do::BitwiseAnd, m.word, {number, m.bits(page_lanes - 1)}), {}};
        for (u32 axis = 0; axis < 3; ++axis)
        {
            if (!away[axis])
                continue;
            const u32 side = 1u << grid.shift[axis], stride = grid.lane_part(axis, 1), to_next = grid.page_part(axis, side);
            const auto along = [&](const Id of, const u32 step, const u32 count) { return m.op(Do::UMod, m.word, {m.op(Do::UDiv, m.word, {of, m.bits(step)}), m.bits(count)}); };
            const Id brick = along(cell.page, to_next, grid.bricks[axis]), in_brick = along(cell.lane, std::max(stride, 1u), side);
            const Spot part = part_of(grid, cells.edge, axis, add(add(times(brick, side), in_brick), away[axis]));
            cell = together({subtract(cell.page, times(brick, to_next)), subtract(cell.lane, times(in_brick, stride)), cell.inside}, part);
        }
        return take_spot(cells, ask_grid(cells), cell);
    }

    // The cells round a place, which is told in cells from the corner of the grid, and the part each has in it.
    void each_corner(const Grid& grid, const Grid::Edge edge, const Point& place, const std::function<void(const Spot& cell, Id share)>& act)
    {
        Spot parts[3][2];
        Id shares[3][2];
        for (u32 axis = 0; axis < 3; ++axis)
        {
            if (grid.cells[axis] == 1)
            {
                parts[axis][0] = {m.bits(0), m.bits(0), {}};
                continue;
            }
            const Id at = difference(place[axis], m.real(0.5f));
            const Id known = both(m.op(Do::FOrdLessThanEqual, m.truth, {m.real(-1e6f), at}), m.op(Do::FOrdLessThanEqual, m.truth, {at, m.real(1e6f)}));
            const Id before = m.math(Math::Floor, m.number, {choose(m.number, known, at, m.real(-1e6f))});
            const Id share = choose(m.number, known, difference(at, before), m.real(0));
            const Id whole = m.op(Do::Bitcast, m.word, {m.op(Do::ConvertFToS, m.type(Do::TypeInt, {32, 1}), {before})});
            parts[axis][0] = part_of(grid, edge, axis, whole);
            parts[axis][1] = part_of(grid, edge, axis, add(whole, 1));
            shares[axis][0] = difference(m.real(1), share);
            shares[axis][1] = share;
        }
        for (u32 z = 0; z < 2; ++z)
            for (u32 y = 0; y < (grid.cells[1] == 1 ? 1u : 2u); ++y)
                for (u32 x = 0; x < 2; ++x)
                {
                    const Id flat = product(shares[0][x], shares[2][z]);
                    act(together(together(parts[0][x], parts[1][y]), parts[2][z]), shares[1][y] ? product(flat, shares[1][y]) : flat);
                }
    }

    std::vector<Id> cells_round(const CellsOf& cells, const Point& place)
    {
        const Asked asked = ask_grid(cells);
        std::vector<Id> sums(4);
        each_corner(grid_of(cells), cells.edge, place, [&](const Spot& cell, const Id share) {
            const std::vector<Id> words = take_spot(cells, asked, cell);
            for (u32 i = 0; i < cells.width; ++i)
            {
                const Id part = product(as_number(words[i]), share);
                sums[i] = sums[i] ? sum(sums[i], part) : part;
            }
        });
        for (u32 i = 0; i < cells.width; ++i)
            sums[i] = as_word(sums[i]);
        return sums;
    }

    // The amounts, held between the least and the greatest of those cells.
    std::vector<Id> held_round(const CellsOf& cells, const Point& place, std::vector<Id> amounts)
    {
        const Asked asked = ask_grid(cells);
        std::vector<Id> least(4), most(4);
        each_corner(grid_of(cells), cells.edge, place, [&](const Spot& cell, Id) {
            const std::vector<Id> words = take_spot(cells, asked, cell);
            for (u32 i = 0; i < cells.width; ++i)
            {
                const Id one = as_number(words[i]);
                least[i] = least[i] ? m.math(Math::FMin, m.number, {least[i], one}) : one;
                most[i] = most[i] ? m.math(Math::FMax, m.number, {most[i], one}) : one;
            }
        });
        for (u32 i = 0; i < cells.width; ++i)
            amounts[i] = as_word(m.math(Math::FMin, m.number, {m.math(Math::FMax, m.number, {amounts[i], least[i]}), most[i]}));
        amounts.resize(4);
        return amounts;
    }

    void pour(const CellsOf& cells, const Id pours, const Point& place, const std::vector<Id>& amounts)
    {
        const Grid& grid = grid_of(cells);
        const Asked asked = ask_grid(cells, false);
        m.when(both(pours, asked.is_there), [&] {
            each_corner(grid, cells.edge, place, [&](const Spot& cell, const Id share) {
                const auto add_all = [&] {
                    for (u32 i = 0; i < cells.width; ++i)
                    {
                        const Id amount = between(product(product(amounts[i], share), m.real(grid.precision)), -1e9f, 1e9f);
                        const Id rounded = m.math(Math::RoundEven, m.number, {amount});
                        const Id whole = m.op(Do::Bitcast, m.word, {m.op(Do::ConvertFToS, m.type(Do::TypeInt, {32, 1}), {rounded})});
                        m.when(is_not(whole, 0), [&] { atomic(Do::AtomicIAdd, Ground, cell_word(cells.grid, asked.ground, asked.columns[i], cell), whole); });
                    }
                };
                if (cell.inside)
                    m.when(cell.inside, add_all);
                else
                    add_all();
            });
        });
    }

    // A dispatch over cells is one of a single grid: its groups are the pages, all of which are there.
    PageOf open_cells()
    {
        m_record = times(of_pass(WORD(Pass, first)), sizeof(Order) / 4);
        const Id number = m.op(Do::CompositeExtract, m.word, {m_group, 0});
        return {number, add(of_record(Orders, WORD(Order, ground)), times(number, page_words(columns_of(m_emitter)))), m.bits(page_lanes)};
    }
    // 1 where the level goes through the cell: a bit for each lane, two words for each page.
    Id in_level(const PageOf& page)
    {
        const Id word = add(add(of_record(Orders, WORD(Order, spawners)), times(page.number, 2)), m.op(Do::ShiftRightLogical, m.word, {m_lane, m.bits(5)}));
        const Id bit = m.op(Do::ShiftRightLogical, m.word, {get(Words, word), m.op(Do::BitwiseAnd, m.word, {m_lane, m.bits(31)})});
        return as_word(m.op(Do::ConvertUToF, m.number, {m.op(Do::BitwiseAnd, m.word, {bit, m.bits(1)})}));
    }
    Id number_of_cell(const PageOf& page) { return add(times(page.number, page_lanes), m_lane); }
    Id own_word(const PageOf& page, const Id column) { return add(add(page.ground, page_head), add(times(column, page_lanes), m_lane)); }
    // A number of a cell of the page as it is read now, for those who go over the cells of their own grid.
    Id own_number(const PageOf& page, const u32 slot, const Id numbers)
    {
        return slot == m_emitter.told.id ? number_of_cell(page)
                                         : out_of_word(get(Ground, own_word(page, column_of(m_number, slot, numbers))), columns_of_grid(m_number).of[slot].half);
    }

    void go_over_cells(const Program& program, const u32 slots, const u32 constants, const std::function<Id(u32 slot)>& attribute, const PageOf& page, const bool waits)
    {
        const Id numbers = of_record(Orders, WORD(Order, numbers));
        const auto told = [&](const u32 slot) { return slot == m_effect.turn ? of_record(Orders, WORD(Order, fill)) : Id{}; };
        const Result result = act(program, slots, numbers, of_record(Orders, constants), attribute, false, told);
        // The others of the page have read it by then.
        if (waits)
            wait();
        for (u32 slot = 0; slot < m_emitter.particle.slots; ++slot)
        {
            if (!result.slots[slot] || slot == m_emitter.told.id)
                continue;
            const auto& doubled = m_emitter.grid->doubled;
            const bool turns = m_stage && std::ranges::any_of(m_emitter.stages[*m_stage].turned, [&](const u32 place) { return doubled[place] == slot; });
            const CellColumns::Of& lies = columns_of_grid(m_number).of[slot];
            const bool has_both = lies.half && result.slots[lies.partner];
            if (has_both && lies.half == 2)
                continue; // the lower one has taken it along
            const Id to = own_word(page, m_stage ? column_of(m_number, slot, numbers, turns) : m.bits(lies.column));
            if (!lies.half)
            {
                put(Ground, to, result.slots[slot]);
                continue;
            }
            const Id partner = has_both ? result.slots[lies.partner] : out_of_word(get(Ground, to), 3 - lies.half);
            put(Ground, to, lies.half == 1 ? word_of_halves(result.slots[slot], partner) : word_of_halves(partner, result.slots[slot]));
        }
    }

    // --------------------------------------------------------------------------------------------------------- Events

    Id scatter(Id bits)
    {
        const auto differ = [&](const u32 by) { return m.op(Do::BitwiseXor, m.word, {bits, m.op(Do::ShiftRightLogical, m.word, {bits, m.bits(by)})}); };
        bits = times(bits = differ(16), 0x7feb352du);
        bits = times(bits = differ(15), 0x846ca68bu);
        return differ(16);
    }

    // The row goes into the event's part of the told, a birth of it into the part of everyone who listens.
    void tell(const Id asked, const u32 event, const std::vector<Id>& row)
    {
        m.when(asked, [&] {
            const Id tellings = of_record(Orders, WORD(Order, telling));
            const auto telling = [&](const u32 which, const u32 word) { return get(Words, add(tellings, which * (sizeof(Telling) / 4) + word)); };
            const Id at = atomic(Do::AtomicIAdd, Counts, telling(event, WORD(Telling, counter)), m.bits(1));
            m.when(below(at, telling(event, WORD(Telling, most))), [&] {
                const Id first = add(telling(event, WORD(Telling, first)), times(at, std::max(u32(row.size()), 1u)));
                for (u32 i = 0; i < row.size(); ++i)
                    put(Told, add(first, i), row[i]);
                for (u32 i = 0; i < m_listeners.size(); ++i)
                {
                    if (m_listeners[i].event != event)
                        continue;
                    const Handler& handler = m_effect.emitters[m_listeners[i].emitter].handlers[m_listeners[i].handler];
                    const u32 which = u32(m_emitter.events.size()) + i;
                    const Id dice = scatter(add(times(at, 0x85ebca6bu),
                        scatter(add(of_record(Orders, WORD(Order, seed)), add(of_record(Orders, WORD(Order, state)), i * 0x9e3779b9u)))));
                    const auto bear = [&] {
                        const u32 spread = handler.most > handler.least ? handler.most - handler.least + 1 : 1;
                        const Id count = spread > 1 ? add(m.op(Do::UMod, m.word, {scatter(add(dice, 1)), m.bits(spread)}), handler.least) : m.bits(handler.least);
                        const Id place = atomic(Do::AtomicIAdd, Counts, telling(which, WORD(Telling, counter)), count);
                        const Id births = telling(which, WORD(Telling, first)), most = telling(which, WORD(Telling, most));
                        m.repeat(count, [&](const Id index) {
                            const Id birth = add(place, index);
                            m.when(below(birth, most), [&] {
                                const Id entry = add(births, times(birth, 2));
                                put(Told, entry, at);
                                put(Told, add(entry, 1), m.op(Do::BitwiseOr, m.word, {index, m.op(Do::ShiftLeftLogical, m.word, {count, m.bits(16)})}));
                            });
                        });
                    };
                    if (handler.chance >= 1)
                        bear();
                    else
                        m.when(below(dice, m.bits(u32(std::clamp(f64(handler.chance), 0., 1.) * 4294967295.))), bear);
                }
            });
        });
    }

    // ---------------------------------------------------------------------------------------------------------- Pages

    // Reads the entry of the group and its order or look. All cells of a page live.
    PageOf open(const u32 ground, const u32 page, const u32 ready)
    {
        const Id entry = get(Entries, add(of_pass(WORD(Pass, first)), m.op(Do::CompositeExtract, m.word, {m_group, 0})));
        m_record = times(m.op(Do::ShiftRightLogical, m.word, {entry, m.bits(entry_page_bits)}), 16);
        const Id in_piece = m.op(Do::BitwiseAnd, m.word, {entry, m.bits(most_pages - 1)});
        const Id number = add(of_record(Orders, page), in_piece);
        const Id first = add(of_record(Orders, ground), times(in_piece, page_words(columns_of(m_emitter))));
        if (m_emitter.grid)
            return {number, first, m.bits(page_lanes)};
        const Id written = below(number, of_record(Orders, ready));
        const Id living = choose(m.word, written, get(Ground, first), m.bits(0));
        return {number, first, living};
    }
    Id column(const PageOf& page, const u32 slot, const Id lane) { return add(add(page.ground, page_head + slot * page_lanes), lane); }

    // How far a particle is seen and where it is.
    struct Extent
    {
        std::array<Id, 3> place;
        Id reach;
    };
    Extent extent(const std::function<Id(u32 slot)>& word)
    {
        const auto of = [&](const Kept& kept) { return kept.slot == no_slot ? m.real(std::bit_cast<float>(kept.bits)) : as_number(word(kept.slot)); };
        Extent made{{of(m_emitter.place[0]), of(m_emitter.place[1]), of(m_emitter.place[2])}, m.real(0)};
        for (const Reach& reach : m_emitter.reach)
            for (u32 i = 0; i < reach.width; ++i)
            {
                const Id size = of(reach.parts[i]);
                const Id whole = m.math(Math::FMax, m.number, {size, m.op(Do::FNegate, m.number, {size})});
                made.reach = m.math(Math::FMax, m.number, {made.reach, m.op(Do::FMul, m.number, {whole, m.real(reach.factor)})});
            }
        return made;
    }

    // The box of the crowd is widened by who lives in the page, `ends` being those of this lane.
    void widen(const std::array<Id, 6>& ends, const Id state)
    {
        m.allow(capability_wave);
        m.allow(capability_wave_arithmetic);
        const Id first = m.op(Do::GroupNonUniformElect, m.truth, {m.bits(scope_wave)});
        std::array<Id, 6> of_wave;
        for (u32 i = 0; i < 6; ++i)
            of_wave[i] = m.op(i < 3 ? Do::GroupNonUniformFMin : Do::GroupNonUniformFMax, m.number, {m.bits(scope_wave), reduce, m.load(m.number, ends[i])});
        m.when(both(first, m.op(Do::FOrdLessThanEqual, m.truth, {of_wave[0], of_wave[3]})), [&] {
            for (u32 i = 0; i < 6; ++i)
            {
                const Id bits = as_word(of_wave[i]);
                const Id sorted = choose(m.word, below(bits, m.bits(0x80000000u)), m.op(Do::BitwiseOr, m.word, {bits, m.bits(0x80000000u)}),
                    m.op(Do::Not, m.word, {bits}));
                atomic(i < 3 ? Do::AtomicUMin : Do::AtomicUMax, States, add(state, i < 3 ? WORD(State, least) + i : WORD(State, greatest) + i - 3), sorted);
            }
        });
    }

    struct Birth
    {
        const Program* program;
        const Births* births;
        const Handler* handler; // none for those of the spawners
    };

    // The living of a page, if a program is given, then the newborn, if there is a birth.
    void go_over(const Program* const living, const Birth* const birth, const bool tells)
    {
        const u32 slots = m_emitter.particle.slots;
        const PageOf page = open(WORD(Order, ground), WORD(Order, page), WORD(Order, ready));
        const Id numbers = of_record(Orders, WORD(Order, numbers)), state = of_record(Orders, WORD(Order, state));
        const Id is_living = below(m_lane, page.living);
        const bool mortal = living && (*living)->alive != no_node;

        std::array<Id, 6> ends;
        for (u32 i = 0; i < 6; ++i)
        {
            ends[i] = m.variable(m.number);
            m.store(ends[i], m.real(i < 3 ? flt_max : -flt_max));
        }
        const auto note = [&](const Extent& of) {
            for (u32 axis = 0; axis < 3; ++axis)
            {
                m.store(ends[axis], m.math(Math::FMin, m.number, {m.load(m.number, ends[axis]), m.op(Do::FSub, m.number, {of.place[axis], of.reach})}));
                m.store(ends[3 + axis], m.math(Math::FMax, m.number, {m.load(m.number, ends[3 + axis]), m.op(Do::FAdd, m.number, {of.place[axis], of.reach})}));
            }
        };

        // First everything is read, what has changed waits until all lanes have.
        std::vector<Id> changed(slots);
        const Id lives = m.variable(m.truth);
        m.store(lives, is_living);
        if (living)
            for (const Program::Write& write : (*living)->writes)
                changed[write.slot] = m.variable(m.word);
        if (living)
            m.when(is_living, [&] {
                std::vector<Id> read(slots);
                const auto attribute = [&](const u32 slot) { return read[slot] ? read[slot] : read[slot] = get(Ground, column(page, slot, m_lane)); };
                const Id constants = of_record(Orders, WORD(Order, constants));
                const Result result = act(*living, slots, numbers, constants, attribute, tells);
                for (u32 slot = 0; slot < slots; ++slot)
                    if (changed[slot])
                        m.store(changed[slot], result.slots[slot]);
                const auto look = [&] { note(extent([&](const u32 slot) { return changed[slot] ? result.slots[slot] : attribute(slot); })); };
                if (result.alive)
                {
                    // What is read once more must have been read before the branch.
                    extent([&](const u32 slot) { return changed[slot] ? result.slots[slot] : attribute(slot); });
                    m.store(lives, result.alive);
                    m.when(result.alive, look);
                }
                else
                    look();
            });

        Id kept = page.living, rank = m_lane;
        if (mortal)
        {
            const Id marks = shared_marks();
            mark(marks, m.load(m.truth, lives));
            wait();
            const Marks counted = count(marks);
            kept = counted.count;
            rank = counted.rank;
            // Somebody died: the columns nobody has changed close up as well.
            m.when(m.op(Do::INotEqual, m.truth, {kept, page.living}), [&] {
                std::vector<u32> still;
                for (u32 slot = 0; slot < slots; ++slot)
                    if (!changed[slot])
                        still.push_back(slot);
                if (still.empty())
                    return;
                std::vector<Id> values;
                for (const u32 slot : still)
                    values.push_back(get(Ground, column(page, slot, m_lane)));
                wait();
                m.when(m.load(m.truth, lives), [&] {
                    for (size_t i = 0; i < still.size(); ++i)
                        put(Ground, column(page, still[i], rank), values[i]);
                });
            });
        }
        if (living)
            m.when(m.load(m.truth, lives), [&] {
                for (u32 slot = 0; slot < slots; ++slot)
                    if (changed[slot])
                        put(Ground, column(page, slot, rank), m.load(m.word, changed[slot]));
            });

        Id whole = kept;
        if (birth)
            whole = add(kept, bear(*birth, page, kept, numbers, state, note, tells));

        if (mortal || birth)
            m.when(is(m_lane, 0), [&] {
                put(Ground, page.ground, whole);
                // After the tick itself the living have been counted already, only what has changed is added.
                const bool counted = !birth || birth->handler;
                atomic(Do::AtomicIAdd, States, add(state, WORD(State, living)), counted ? subtract(whole, page.living) : whole);
                m.when(is_not(whole, 0), [&] { atomic(Do::AtomicUMax, States, add(state, WORD(State, pages)), add(page.number, 1)); });
            });
        widen(ends, state);
    }

    static bool is_of_world(const Handler& handler) { return handler.emitter == no_slot; }

    // Answers how many have been born into the page.
    Id bear(const Birth& birth, const PageOf& page, const Id kept, const Id numbers, const Id state, const std::function<void(const Extent&)>& note, const bool tells)
    {
        const u32 slots = m_emitter.particle.slots;
        const Id pair = shared(m.type(Do::TypeArray, {m.word, m.bits(2)}));
        // The births this page has room for are given out of those of the crowd.
        Id hearing;
        const auto heard = [&](const u32 word) { return get(Words, add(hearing, word)); };
        if (birth.handler)
            hearing = of_record(Orders, WORD(Order, hearing));
        m.when(both(is(m_lane, 0), below(kept, m.bits(page_lanes))), [&] {
            const Id free = subtract(m.bits(page_lanes), kept);
            const auto give = [&](const Write of, const Id counter, const Id room) {
                const Id before = atomic(Do::AtomicIAdd, of, counter, free);
                const Id left = choose(m.word, below(before, room), subtract(room, before), m.bits(0));
                m.store(mark_cell(pair, m.bits(0)), before);
                m.store(mark_cell(pair, m.bits(1)), least(free, left));
            };
            if (birth.handler)
            {
                const Id most = heard(WORD(Telling, most));
                const Id told = is_of_world(*birth.handler) ? most : least(get(Counts, heard(WORD(Telling, counter))), most);
                m.when(is_not(told, 0), [&] { give(Counts, heard(WORD(Telling, of)), told); });
            }
            else
                m.when(both(is_not(of_record(Orders, WORD(Order, births)), 0), below(page.number, of_record(Orders, WORD(Order, fill)))),
                    [&] { give(States, add(state, WORD(State, taken)), get(States, add(state, WORD(State, room)))); });
        });
        wait();
        const Id first = m.load(m.word, mark_cell(pair, m.bits(0))), count_all = m.load(m.word, mark_cell(pair, m.bits(1)));

        const bool mortal = (*birth.program)->alive != no_node;
        const Id marks = mortal ? shared_marks() : Id();
        const Id born = below(m_lane, count_all);
        const Id lives = m.variable(m.truth);
        m.store(lives, born);
        std::vector<Id> values(slots);
        for (Id& value : values)
            value = m.variable(m.word);
        m.when(born, [&] {
            const Id number = add(first, m_lane);
            const Births& births = *birth.births;
            const u32 of_births = births.slots;
            std::vector<Id> told(of_births);
            const auto tell_of = [&](const u32 slot, const Id value) {
                if (slot != no_slot)
                    told[slot] = value;
            };
            const Id dt = of_record(Orders, WORD(Order, dt));
            if (birth.handler)
            {
                const Id entry = add(heard(WORD(Telling, first)), times(number, 2));
                // What the world has told lies among the words, and all of it is there.
                const bool of_world = is_of_world(*birth.handler);
                const auto told_word = [&](const Id at) { return of_world ? get(Words, at) : get(Told, at); };
                const Id row = told_word(entry), which = told_word(add(entry, 1));
                const Id rows = add(hearing, sizeof(Telling) / 4); // of the event itself, behind it
                const Handler& handler = *birth.handler;
                u32 width = handler.record.slots;
                if (handler.emitter != no_slot)
                    width = std::ranges::find(m_effect.emitters[handler.emitter].events, handler.event, &Event::name)->record.slots;
                const Id cells = add(get(Words, add(rows, WORD(Telling, first))), times(row, std::max(width, 1u)));
                for (const auto& [from, to] : birth.handler->taken)
                    told[slots + to] = told_word(add(cells, from));
                tell_of(births.fraction, m.bits(std::bit_cast<u32>(1.f)));
                tell_of(births.dt, m.bits(0));
                tell_of(births.index, m.op(Do::BitwiseAnd, m.word, {which, m.bits(0xffff)}));
                tell_of(births.count, m.op(Do::ShiftRightLogical, m.word, {which, m.bits(16)}));
                tell_of(births.group, m.bits(0));
                // Numbers of their own, far from those of the spawners' newborn.
                tell_of(births.id, add(of_record(Orders, WORD(Order, next)), add(number, 0x40000000u)));
            }
            else
                spawned(births, number, dt, tell_of);
            const Result result = act(*birth.program, slots, numbers, of_record(Orders, WORD(Order, birth_constants)),
                [&](const u32 slot) { return slot < told.size() && told[slot] ? told[slot] : m.bits(0); }, tells);
            const auto of = [&](const u32 slot) { return result.slots[slot] ? result.slots[slot] : m.bits(0); };
            for (u32 slot = 0; slot < slots; ++slot)
                m.store(values[slot], of(slot));
            const auto look = [&] { note(extent(of)); };
            if (mortal)
            {
                m.store(lives, result.alive);
                m.when(result.alive, look);
            }
            else
                look();
        });
        Id count_born = count_all, rank = m_lane;
        if (mortal)
        {
            mark(marks, m.load(m.truth, lives));
            wait();
            const Marks counted = count(marks);
            count_born = counted.count;
            rank = counted.rank;
        }
        m.when(m.load(m.truth, lives), [&] {
            const Id lane = add(kept, rank);
            for (u32 slot = 0; slot < slots; ++slot)
                put(Ground, column(page, slot, lane), m.load(m.word, values[slot]));
        });
        return count_born;
    }

    // Which spawner a birth is of and when it happens.
    void spawned(const Births& births, const Id number, const Id dt, const std::function<void(u32 slot, Id value)>& tell_of)
    {
        const Id spawners = of_record(Orders, WORD(Order, spawners));
        const auto cell_of = [&](const u32 spawner, const u32 word) { return get(Words, add(spawners, spawner * (sizeof(Spawned) / 4) + word)); };
        const u32 count = std::max(u32(m_emitter.spawners.size()), 1u);
        Id begin = m.bits(0), end = cell_of(0, WORD(Spawned, end)), first = cell_of(0, WORD(Spawned, first)), every = cell_of(0, WORD(Spawned, every)),
           group = cell_of(0, WORD(Spawned, group));
        for (u32 i = 1; i < count; ++i)
        {
            const Id mine = below(number, end); // of one before this
            const auto pick = [&](const Id now, const Id next) { return choose(m.word, mine, now, next); };
            const Id its_end = cell_of(i, WORD(Spawned, end));
            first = pick(first, cell_of(i, WORD(Spawned, first)));
            every = pick(every, cell_of(i, WORD(Spawned, every)));
            group = pick(group, cell_of(i, WORD(Spawned, group)));
            begin = pick(begin, end);
            end = pick(end, its_end);
        }
        const Id index = subtract(number, begin);
        const Id at = m.op(Do::FAdd, m.number,
            {as_number(first), m.op(Do::FMul, m.number, {as_number(every), m.op(Do::ConvertUToF, m.number, {index})})});
        const Id tick = as_number(dt);
        if (births.fraction != no_slot)
            tell_of(births.fraction, choose(m.word, m.op(Do::FOrdLessThan, m.truth, {m.real(0), tick}), as_word(m.op(Do::FDiv, m.number, {at, tick})), m.bits(0)));
        if (births.dt != no_slot)
            tell_of(births.dt, as_word(m.op(Do::FSub, m.number, {tick, at})));
        if (births.id != no_slot)
            tell_of(births.id, add(of_record(Orders, WORD(Order, next)), number));
        if (births.index != no_slot)
            tell_of(births.index, index);
        if (births.count != no_slot)
            tell_of(births.count, subtract(end, begin));
        if (births.group != no_slot)
            tell_of(births.group, group);
    }

    // -------------------------------------------------------------------------------------------------------- Meetings

    Id same_cell(const Id a, const Id b) { return m.op(Do::IEqual, m.truth, {a, b}); }
    std::array<Id, 3> cells_at(const std::span<const Id> place, const float size)
    {
        std::array<Id, 3> cells;
        for (u32 axis = 0; axis < 3; ++axis)
            cells[axis] = m.op(Do::Bitcast, m.word,
                {m.op(Do::ConvertFToS, m.type(Do::TypeInt, {32, 1}), {m.math(Math::Floor, m.number, {product(place[axis], m.real(1 / size))})})});
        return cells;
    }
    // Cells side by side along the first axis are side by side in the table.
    Id cell_of_row(const Id x, const Id y, const Id z, const Id mask)
    {
        const Id mixed = m.op(Do::BitwiseXor, m.word, {times(y, 0x9e3779b1u), times(z, 0x85ebca77u)});
        const Id row = m.op(Do::BitwiseXor, m.word, {mixed, m.op(Do::ShiftRightLogical, m.word, {mixed, m.bits(15)})});
        return m.op(Do::BitwiseAnd, m.word, {add(x, row), mask});
    }
    Id of_meeting(const u32 word) { return get(Words, add(of_record(Orders, WORD(Order, hearing)), word)); }

    // Whom of the group's page it is about, and the cell of each.
    Id cell_of_lane(const Stage& stage, const PageOf& page)
    {
        const Id mask = of_meeting(WORD(Meeting, mask));
        if (stage.meets == Stage::Meets::Linked)
            return m.op(Do::BitwiseAnd, m.word, {get(Ground, column(page, m_emitter.told.id, m_lane)), mask});
        if (!is_by_place(m_effect, stage))
            return m.bits(0);
        std::array<Id, 3> place;
        for (u32 axis = 0; axis < 3; ++axis)
            place[axis] = as_number(get(Ground, column(page, m_emitter.place[axis].slot, m_lane)));
        const std::array<Id, 3> cells = cells_at(place, stage.within);
        return cell_of_row(cells[0], cells[1], cells[2], mask);
    }

    // Runs `act_with` with the row of each other one that may be near.
    void each_near(const Stage& stage, const std::function<Id(u32 axis)>& own_place, const std::function<void(Id row)>& act_with)
    {
        const Id table = of_meeting(WORD(Meeting, table)), mask = of_meeting(WORD(Meeting, mask)), rows = of_meeting(WORD(Meeting, rows));
        const u32 width = row_words(m_effect, stage);
        const Id count_all = get(Told, add(table, mask));
        if (!is_by_place(m_effect, stage))
        {
            m.repeat(least(count_all, m.bits(g_kernels->most_met)), [&](const Id i) { act_with(add(rows, times(i, width))); });
            return;
        }
        const std::array<Id, 3> first_place{own_place(0), own_place(1), own_place(2)};
        const std::array<Id, 3> cells = cells_at(first_place, stage.within);
        m.repeat(m.bits(9), [&](const Id i) {
            const Id y = subtract(add(cells[1], m.op(Do::UMod, m.word, {i, m.bits(3)})), m.bits(1));
            const Id z = subtract(add(cells[2], m.op(Do::UDiv, m.word, {i, m.bits(3)})), m.bits(1));
            // Three cells side by side, which may go on from the end of the table to its beginning.
            const Id first = cell_of_row(subtract(cells[0], m.bits(1)), y, z, mask);
            const Id last = m.op(Do::BitwiseAnd, m.word, {add(first, 2), mask});
            const Id start = choose(m.word, is(first, 0), m.bits(0), get(Told, add(table, m.op(Do::BitwiseAnd, m.word, {subtract(first, m.bits(1)), mask}))));
            const Id end = get(Told, add(table, last));
            const Id count = add(subtract(end, start), choose(m.word, below(last, first), count_all, m.bits(0)));
            m.repeat(least(count, m.bits(g_kernels->most_met_of_row)), [&](const Id k) {
                const Id straight = add(start, k);
                const Id at = choose(m.word, below(straight, count_all), straight, subtract(straight, count_all));
                const Id row = add(rows, times(at, width));
                std::array<Id, 3> place;
                for (u32 axis = 0; axis < 3; ++axis)
                    place[axis] = as_number(get(Told, add(row, axis)));
                const std::array<Id, 3> its = cells_at(place, stage.within);
                Id square = m.real(0);
                for (u32 axis = 0; axis < 3; ++axis)
                {
                    const Id way = difference(place[axis], own_place(axis));
                    square = sum(square, product(way, way));
                }
                // Another row of cells may have the same place in the table: whoever is there is met with that row.
                const Id is_here = both(same_cell(its[1], y), same_cell(its[2], z));
                m.when(both(is_here, is_less(square, m.real(stage.within * stage.within))), [&] { act_with(row); });
            });
        });
    }

    // Runs `act_with` with the row of the one that has the number, if there is one.
    void find_linked(const Stage& stage, const Id number, const std::function<void(Id row)>& act_with)
    {
        const Id table = of_meeting(WORD(Meeting, table)), rows = of_meeting(WORD(Meeting, rows));
        const u32 width = row_words(m_effect, stage);
        const Id mask = of_meeting(WORD(Meeting, mask)), cell = m.op(Do::BitwiseAnd, m.word, {number, mask});
        const Id start = choose(m.word, is(cell, 0), m.bits(0), get(Told, add(table, m.op(Do::BitwiseAnd, m.word, {subtract(cell, m.bits(1)), mask}))));
        const Id found = m.variable(m.word);
        m.store(found, m.bits(~0u));
        m.repeat(least(subtract(get(Told, add(table, cell)), start), m.bits(g_kernels->most_of_number)), [&](const Id k) {
            const Id row = add(rows, times(add(start, k), width));
            m.when(m.op(Do::IEqual, m.truth, {get(Told, row), number}), [&] { m.store(found, row); });
        });
        const Id row = m.load(m.word, found);
        m.when(is_not(row, ~0u), [&] { act_with(row); });
    }

    void meet(const Stage& stage)
    {
        const u32 slots = m_emitter.particle.slots;
        const PageOf page = open(WORD(Order, ground), WORD(Order, page), WORD(Order, ready));
        const Id numbers = of_record(Orders, WORD(Order, numbers)), constants = of_record(Orders, WORD(Order, constants));
        std::array<Id, 6> ends;
        for (u32 i = 0; i < 6; ++i)
        {
            ends[i] = m.variable(m.number);
            m.store(ends[i], m.real(i < 3 ? flt_max : -flt_max));
        }
        std::vector<Id> changed(slots);
        for (const Program::Write& write : stage.program->writes)
            changed[write.slot] = m.variable(m.word);
        const std::vector<u32> row_slots = slots_of_row(m_effect, stage);
        m.when(below(m_lane, page.living), [&] {
            // All of it is read before the loops, what changes is kept in them.
            std::vector<Id> read(slots);
            const auto need = [&](const u32 slot) {
                if (slot < slots && !read[slot])
                    read[slot] = get(Ground, column(page, slot, m_lane));
            };
            for (const Step& step : stage.program->steps)
                if (step.op == Op::Attribute)
                    need(step.a);
            for (const Kept& link : stage.links)
                need(link.slot);
            for (const Kept& axis : m_emitter.place)
                need(axis.slot);
            for (const Reach& reach : m_emitter.reach)
                for (u32 i = 0; i < reach.width; ++i)
                    need(reach.parts[i].slot);
            for (u32 slot = 0; slot < slots; ++slot)
                if (changed[slot])
                {
                    need(slot);
                    m.store(changed[slot], read[slot]);
                }
            const auto own = [&](const u32 slot) { return changed[slot] ? m.load(m.word, changed[slot]) : read[slot]; };
            const auto own_place = [&](const u32 axis) {
                const Kept& kept = m_emitter.place[axis];
                return kept.slot == no_slot ? m.real(std::bit_cast<float>(kept.bits)) : as_number(own(kept.slot));
            };
            const auto act_with = [&](const Id row) {
                std::map<u32, Id> cells; // each is read once
                const auto told = [&](const u32 slot) {
                    for (const Stage::Told& of : stage.others)
                        if (slot >= of.to && slot < of.to + of.width)
                        {
                            Id& cell = cells[slot];
                            if (!cell)
                                cell = get(Told, add(row, u32(std::ranges::find(row_slots, of.from + slot - of.to) - row_slots.begin())));
                            return cell;
                        }
                    return Id();
                };
                const bool linked = stage.meets == Stage::Meets::Linked;
                std::vector<Id> loaded(slots);
                const auto attribute = [&](const u32 slot) {
                    if (slot < slots)
                        return loaded[slot] ? loaded[slot] : loaded[slot] = own(slot);
                    return slot == stage.met ? m.bits(~0u) : told(slot);
                };
                const Result result = act(stage.program, slots, numbers, constants, attribute, false, linked ? Column() : Column(told));
                for (u32 slot = 0; slot < slots; ++slot)
                    if (changed[slot])
                        m.store(changed[slot], result.slots[slot]);
            };
            if (stage.meets == Stage::Meets::Linked)
                for (const Kept& link : stage.links)
                    find_linked(stage, link.slot == no_slot ? m.bits(link.bits) : read[link.slot], act_with);
            else
                each_near(stage, own_place, act_with);
            const Extent its = extent(own);
            for (u32 axis = 0; axis < 3; ++axis)
            {
                m.store(ends[axis], difference(its.place[axis], its.reach));
                m.store(ends[3 + axis], sum(its.place[axis], its.reach));
            }
            for (u32 slot = 0; slot < slots; ++slot)
                if (changed[slot])
                    put(Ground, column(page, slot, m_lane), m.load(m.word, changed[slot]));
        });
        widen(ends, of_record(Orders, WORD(Order, state)));
    }

    // Of the entry of the group: which block of its table it is about.
    Id open_block()
    {
        const Id entry = get(Entries, add(of_pass(WORD(Pass, first)), m.op(Do::CompositeExtract, m.word, {m_group, 0})));
        m_record = times(m.op(Do::ShiftRightLogical, m.word, {entry, m.bits(entry_page_bits)}), 16);
        return m.op(Do::BitwiseAnd, m.word, {entry, m.bits(most_pages - 1)});
    }
    static constexpr u32 cells_of_lane = block_cells / page_lanes;

    std::vector<u32> finish() { return m.finish(page_lanes); }

public:
    Writer(const Effect& effect, const u32 emitter)
        : m_effect(effect), m_emitter(effect.emitters[emitter]), m_number(emitter), m_listeners(listeners_of(effect, emitter))
    {
        read_place();
    }

    // Of the invocation.
    void read_place()
    {
        m_lane = m.input(m.word, built_in_lane);
        m_group = m.input(m.type(Do::TypeVector, {m.word, 3}), built_in_group);
        m_lane = m.load(m.word, m_lane);
        m_group = m.load(m.type(Do::TypeVector, {m.word, 3}), m_group);
    }

    // Without an emitter: only what all crowds have in common is written.
    explicit Writer(const Effect& none) : m_effect(none), m_emitter(none.emitters[0]) { read_place(); }

    std::vector<u32> beginning()
    {
        const Id number = add(times(m.op(Do::CompositeExtract, m.word, {m_group, 0}), page_lanes), m_lane);
        m.when(below(number, of_pass(WORD(Pass, count))), [&] {
            m_record = times(add(of_pass(WORD(Pass, first)), number), sizeof(Order) / 4);
            // One crowd's pieces have the same state.
            m.when(is(of_record(Orders, WORD(Order, page)), 0), [&] { begin_state(); });
        });
        return finish();
    }

    void begin_state()
    {
        const Id state = of_record(Orders, WORD(Order, state)), most = of_record(Orders, WORD(Order, most));
        const auto cell_of = [&](const u32 word) { return add(state, word); };
        const Id before = choose(m.word, is_not(of_record(Orders, WORD(Order, ready)), 0), get(States, cell_of(WORD(State, living))), m.bits(0));
        put(States, cell_of(WORD(State, room)), least(of_record(Orders, WORD(Order, births)), subtract(most, least(before, most))));
        for (const u32 word : {WORD(State, living), WORD(State, taken), WORD(State, pages)})
            put(States, cell_of(word), m.bits(0));
        for (u32 axis = 0; axis < 3; ++axis)
        {
            put(States, cell_of(WORD(State, least) + axis), m.bits(~0u));
            put(States, cell_of(WORD(State, greatest) + axis), m.bits(0));
        }
    }

    std::vector<u32> life()
    {
        const Births births(m_emitter.particle, m_emitter.born);
        const Birth birth{&m_emitter.spawn, &births, nullptr};
        go_over(m_emitter.update.empty() ? nullptr : &m_emitter.update, &birth, !m_emitter.events.empty());
        return finish();
    }
    std::vector<u32> birth(const u32 handler)
    {
        const Handler& heard = m_emitter.handlers[handler];
        const Births births(m_emitter.particle, heard.born);
        const Birth birth{&heard.spawn, &births, &heard};
        go_over(nullptr, &birth, false);
        return finish();
    }
    std::vector<u32> cells()
    {
        const Births births(m_emitter.particle, m_emitter.born);
        const PageOf page = open_cells();
        go_over_cells(m_emitter.spawn, births.slots, WORD(Order, birth_constants), [&](const u32 slot) {
            return slot == births.id || slot == births.index ? number_of_cell(page)
                : slot == births.fraction                    ? m.bits(std::bit_cast<u32>(1.f))
                : slot == births.count                       ? m.bits(m_emitter.most)
                : slot == births.in_level                    ? in_level(page)
                                                             : m.bits(0);
        }, page, false);
        return finish();
    }
    std::vector<u32> stage(const u32 number)
    {
        const Stage& stage = m_emitter.stages[number];
        m_stage = number;
        if (m_emitter.grid)
        {
            const PageOf page = open_cells();
            const Id numbers = of_record(Orders, WORD(Order, numbers));
            std::vector<Id> read(m_emitter.particle.slots);
            go_over_cells(stage.program, u32(read.size()), WORD(Order, constants),
                [&](const u32 slot) { return read[slot] ? read[slot] : read[slot] = own_number(page, slot, numbers); }, page, stage.in_place);
        }
        else if (stage.meets == Stage::Meets::Nobody)
            go_over(&stage.program, nullptr, false);
        else
            meet(stage);
        return finish();
    }

    std::vector<u32> emptying()
    {
        const Id block = open_block();
        const Id first = add(of_meeting(WORD(Meeting, table)), add(times(block, block_cells), times(m_lane, cells_of_lane)));
        for (u32 i = 0; i < cells_of_lane; ++i)
            put(Told, add(first, i), m.bits(0));
        m.when(is(m_lane, 0), [&] { put(Told, add(of_meeting(WORD(Meeting, sums)), block), m.bits(0)); });
        return finish();
    }

    std::vector<u32> counting(const Stage& stage)
    {
        const PageOf page = open(WORD(Order, ground), WORD(Order, page), WORD(Order, ready));
        m.when(below(m_lane, page.living), [&] {
            const Id cell_number = cell_of_lane(stage, page);
            atomic(Do::AtomicIAdd, Told, add(of_meeting(WORD(Meeting, table)), cell_number), m.bits(1));
            atomic(Do::AtomicIAdd, Told, add(of_meeting(WORD(Meeting, sums)), m.op(Do::UDiv, m.word, {cell_number, m.bits(block_cells)})), m.bits(1));
        });
        return finish();
    }

    // How many are in the cells before each cell of a block: in the blocks before it, then in the block itself.
    std::vector<u32> summing()
    {
        const Id block = open_block(), sums = of_meeting(WORD(Meeting, sums));
        const Id of_blocks = shared(m.word), of_lanes = shared(m.type(Do::TypeArray, {m.word, m.bits(page_lanes)}));
        const Id total = m.variable(m.word);
        m.store(total, m.bits(0));
        const Id blocks_of_lane = choose(m.word, below(m_lane, block),
            m.op(Do::UDiv, m.word, {add(subtract(block, m_lane), page_lanes - 1), m.bits(page_lanes)}), m.bits(0));
        m.repeat(blocks_of_lane, [&](const Id i) { m.store(total, add(m.load(m.word, total), get(Told, add(sums, add(m_lane, times(i, page_lanes)))))); });
        m.op(Do::AtomicIAdd, m.word, {of_blocks, m.bits(scope_group), m.bits(0), m.load(m.word, total)});
        const Id first = add(of_meeting(WORD(Meeting, table)), add(times(block, block_cells), times(m_lane, cells_of_lane)));
        std::array<Id, cells_of_lane> counts;
        Id mine = m.bits(0);
        for (u32 i = 0; i < cells_of_lane; ++i)
            mine = add(mine, counts[i] = get(Told, add(first, i)));
        m.store(mark_cell(of_lanes, m_lane), mine);
        wait();
        m.store(total, m.load(m.word, of_blocks));
        m.repeat(m_lane, [&](const Id i) { m.store(total, add(m.load(m.word, total), m.load(m.word, mark_cell(of_lanes, i)))); });
        Id before = m.load(m.word, total);
        for (u32 i = 0; i < cells_of_lane; ++i)
        {
            put(Told, add(first, i), before);
            before = add(before, counts[i]);
        }
        return finish();
    }

    // The table says where the next of a cell goes, and once all have come where those of the cell end.
    std::vector<u32> placing(const Stage& stage)
    {
        const PageOf page = open(WORD(Order, ground), WORD(Order, page), WORD(Order, ready));
        m.when(below(m_lane, page.living), [&] {
            const Id at = atomic(Do::AtomicIAdd, Told, add(of_meeting(WORD(Meeting, table)), cell_of_lane(stage, page)), m.bits(1));
            const std::vector<u32> of = slots_of_row(m_effect, stage);
            const Id row = add(of_meeting(WORD(Meeting, rows)), times(at, row_words(m_effect, stage)));
            for (u32 i = 0; i < of.size(); ++i)
                put(Told, add(row, i), get(Ground, column(page, of[i], m_lane)));
        });
        return finish();
    }

    std::vector<u32> look(const u32 number)
    {
        const Renderer& renderer = m_emitter.renderers[number];
        const bool sorted = is_sorted(renderer);
        const PageOf page = open(WORD(Look, ground), WORD(Look, page), WORD(Look, ready));
        const Id is_living = below(m_lane, page.living);
        const std::span<const Cell> cells = cells_of(renderer.shown);
        const u32 width = u32(cells.size());
        const bool of_cells = is_of_cells(renderer.shown);
        const Id seen = m.variable(m.truth), key = m.variable(m.word);
        m.store(seen, m.yes_or_no(false));
        std::vector<Id> packed(width);
        for (u32 i = 0; i < width; ++i)
            if (cells[i].what != Cell::Nothing)
                packed[i] = m.variable(m.word);

        m.when(is_living, [&] {
            std::vector<Id> read(m_emitter.particle.slots);
            const auto attribute = [&](const u32 slot) {
                if (!read[slot])
                    read[slot] = m_emitter.grid ? own_number(page, slot, of_record(Orders, WORD(Look, numbers))) : get(Ground, column(page, slot, m_lane));
                return read[slot];
            };
            const Result result = act(renderer.program, renderer.record.slots, of_record(Orders, WORD(Look, numbers)), of_record(Orders, WORD(Look, constants)), attribute);
            const auto of = [&](const u32 slot) { return result.slots[slot] ? result.slots[slot] : m.bits(0); };
            // In the picture: the record's place, which is one of the world, with the particle's reach.
            const Id view = of_record(Orders, WORD(Look, view));
            const Extent its = extent(attribute);
            std::array<Id, 3> place;
            for (u32 axis = 0; axis < 3; ++axis)
                place[axis] = as_number(of(axis));
            const auto before = [&](const u32 word) {
                Id sum = as_number(get(Words, add(view, word + 3)));
                for (u32 axis = 0; axis < 3; ++axis)
                    sum = m.op(Do::FAdd, m.number, {sum, m.op(Do::FMul, m.number, {place[axis], as_number(get(Words, add(view, word + axis)))})});
                return sum;
            };
            Id inside = result.alive ? result.alive : m.yes_or_no(true);
            const Id behind = m.op(Do::FNegate, m.number, {its.reach});
            // A point of a ribbon out of sight may have a neighbour in it.
            for (u32 side = 0; side < 6 && renderer.shown != Shown::Ribbon && !of_cells; ++side)
                inside = both(inside, m.op(Do::FOrdLessThanEqual, m.truth, {behind, before(side * 4)}));
            m.store(seen, inside);
            if (sorted)
            {
                const Id depth = m.math(Math::FMax, m.number, {before(WORD(View, way)), m.real(0)});
                const Id near_first = m.op(Do::ShiftRightLogical, m.word, {as_word(depth), m.bits(31 - depth_bits)});
                m.store(key, subtract(m.bits((1u << depth_bits) - 2), least(near_first, m.bits((1u << depth_bits) - 2))));
            }
            const Id pair = m.type(Do::TypeVector, {m.number, 2});
            for (u32 i = 0; i < width; ++i)
                switch (cells[i].what)
                {
                case Cell::Nothing: break;
                case Cell::Whole: m.store(packed[i], of(cells[i].first)); break;
                case Cell::Halves:
                    m.store(packed[i], m.math(Math::PackHalf2x16, m.word, {m.op(Do::CompositeConstruct, pair,
                        {as_number(of(cells[i].first)), cells[i].second == Cell::none ? m.real(0) : as_number(of(cells[i].second))})}));
                    break;
                case Cell::Given: m.store(packed[i], of_record(Orders, WORD(Look, given))); break;
                }
        });

        if (of_cells)
        {
            const Id to = add(times(of_record(Orders, WORD(Look, records)), cells_in_record), times(add(times(page.number, page_lanes), m_lane), width));
            for (u32 i = 0; i < width; ++i)
                put(Told, add(to, i), packed[i] ? choose(m.word, m.load(m.truth, seen), m.load(m.word, packed[i]), m.bits(0)) : m.bits(0));
            return finish();
        }
        const Id marks = shared_marks();
        mark(marks, m.load(m.truth, seen));
        wait();
        const Marks counted = count(marks);
        const Id records = of_record(Orders, WORD(Look, records)), counter = of_record(Orders, WORD(Look, counter));
        Id at;
        if (sorted)
        {
            const Id place = add(times(page.number, page_lanes), m_lane);
            at = add(records, place);
            m.when(both(is(m_lane, 0), is_not(counted.count, 0)), [&] { atomic(Do::AtomicIAdd, Counts, counter, counted.count); });
            const Id entry = times(add(of_record(Orders, WORD(Look, keys)), place), 2);
            const Id none = m.bits((1u << depth_bits) - 1);
            const Id depth = choose(m.word, m.load(m.truth, seen), m.load(m.word, key), none);
            put(Keys, entry, m.op(Do::BitwiseOr, m.word, {depth, m.op(Do::ShiftLeftLogical, m.word, {of_record(Orders, WORD(Look, order)), m.bits(depth_bits)})}));
            put(Keys, add(entry, 1), at);
        }
        else
        {
            const Id first = shared(m.word);
            m.when(both(is(m_lane, 0), is_not(counted.count, 0)), [&] { m.store(first, atomic(Do::AtomicIAdd, Counts, counter, counted.count)); });
            wait();
            at = add(add(records, m.load(m.word, first)), counted.rank);
        }
        m.when(m.load(m.truth, seen), [&] {
            const Id to = times(at, cells_in_record);
            for (u32 i = 0; i < cells_in_record; ++i)
                if (packed[i])
                    put(Told, add(to, i), m.load(m.word, packed[i]));
        });
        return finish();
    }
};
#undef WORD
} // namespace

std::vector<Listener> listeners_of(const Effect& effect, const u32 emitter)
{
    std::vector<Listener> found;
    const std::vector<Event>& events = effect.emitters[emitter].events;
    for (u32 other = 0; other < effect.emitters.size(); ++other)
        for (u32 i = 0; i < effect.emitters[other].handlers.size(); ++i)
        {
            const Handler& handler = effect.emitters[other].handlers[i];
            const auto event = std::ranges::find(events, handler.event, &Event::name);
            if (handler.emitter == emitter && event != events.end())
                found.push_back({other, i, u32(event - events.begin())});
        }
    return found;
}

bool is_sorted(const Renderer& renderer)
{
    return (renderer.shown == Shown::Sprites || renderer.shown == Shown::Mesh) && renderer.settings.text("sort", "depth") != "none";
}

std::vector<u32> make_beginning()
{
    Effect none;
    none.emitters.emplace_back();
    return Writer(none).beginning();
}
CellColumns::CellColumns(const Emitter& grid) : of(grid.particle.slots)
{
    const std::vector<u32>& doubled = grid.grid->doubled;
    std::map<std::vector<bool>, u32> alone; // by the passes that turn it
    for (const u32 slot : grid.grid->halves)
    {
        std::vector<bool> turning;
        const u32 place = u32(std::ranges::find(doubled, slot) - doubled.begin());
        for (const Stage& stage : grid.stages)
            turning.push_back(std::ranges::contains(stage.turned, place));
        turning.push_back(place < doubled.size());
        const auto [waiting, is_first] = alone.try_emplace(std::move(turning), slot);
        if (is_first)
            continue;
        of[waiting->second] = {.half = 1, .partner = slot};
        of[slot] = {.half = 2, .partner = waiting->second};
        alone.erase(waiting);
    }
    for (Of& it : of)
        it.column = it.other = it.half == 2 ? of[it.partner].column : count++;
    for (const u32 slot : doubled)
        if (of[slot].half != 2)
            of[slot].other = count++;
    for (Of& it : of)
        if (it.half == 2)
            it.other = of[it.partner].other;
}
u32 columns_of(const Emitter& emitter) { return emitter.grid ? CellColumns(emitter).count : emitter.particle.slots; }
bool is_turned(const Emitter& grid, const u32 place, const u32 stages)
{
    u32 turns = 0;
    for (const Stage& stage : grid.stages | std::views::take(stages))
        if (std::ranges::contains(stage.turned, place))
            turns += stage.repeats;
    return turns % 2;
}
u32 grid_row(const Effect& effect, const u32 emitter) { return effect.instance.slots + effect.body_points * 9 + emitter * u32(sizeof(GridRow) / 4); }

std::vector<u32> make_cells(const Effect& effect, const u32 emitter) { return Writer(effect, emitter).cells(); }
std::vector<u32> make_life(const Effect& effect, const u32 emitter) { return Writer(effect, emitter).life(); }
std::vector<u32> make_birth(const Effect& effect, const u32 emitter, const u32 handler) { return Writer(effect, emitter).birth(handler); }
std::vector<u32> make_stage(const Effect& effect, const u32 emitter, const u32 stage) { return Writer(effect, emitter).stage(stage); }
std::vector<u32> make_emptying()
{
    Effect none;
    none.emitters.emplace_back();
    return Writer(none).emptying();
}
std::vector<u32> make_summing()
{
    Effect none;
    none.emitters.emplace_back();
    return Writer(none).summing();
}
std::vector<u32> make_counting(const Effect& effect, const Stage& stage) { return Writer(effect, stage.of).counting(stage); }
std::vector<u32> make_placing(const Effect& effect, const Stage& stage) { return Writer(effect, stage.of).placing(stage); }
u32 row_words(const Effect& effect, const Stage& stage) { return std::max(u32(slots_of_row(effect, stage).size()), 1u); }
std::vector<u32> make_look(const Effect& effect, const u32 emitter, const u32 renderer) { return Writer(effect, emitter).look(renderer); }
} // namespace effects::card

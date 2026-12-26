// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Kernel.h"
#include "Module.h"

#include "xrEffects/Play/Show.h"
#include "xrEffects/Play/Troupe.h"
#include "xrEffects/Program/Functions.h"

#include <algorithm>
#include <bit>
#include <functional>
#include <optional>
#include <ranges>

namespace effects::card
{
namespace
{
// Of the renderer's registers (gvk_shader.h): t0 and u0.
constexpr u32 read_binding = 16, write_binding = 64;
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

class Writer
{
    Module m;
    const Effect& m_effect;
    const Emitter& m_emitter;
    std::vector<Listener> m_listeners;
    std::array<Id, reads> m_reads{};
    std::array<Id, writes> m_writes{};
    Id m_read_type, m_write_type, m_pass;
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
            const Id type = m.new_type(Do::TypeStruct, {m.word, m.word, m.word, m.word});
            m.decorate(type, {decoration_block});
            for (u32 i = 0; i < 4; ++i)
                m.decorate_member(type, i, {decoration_offset, i * 4});
            m_pass = m.global(Storage::Uniform, type);
            m.decorate(m_pass, {decoration_set, 0});
            m.decorate(m_pass, {decoration_binding, 0});
        }
        return m.load(m.word, m.op(Do::AccessChain, m.pointer(Storage::Uniform, m.word), {m_pass, m.bits(word)}));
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

    // The numbers of a step under each of the names its bits may have.
    struct Number
    {
        Id word, number, truth;
    };

    Result act(const Program& program, const u32 slots, const Id numbers, const Id constants, const Column& attribute, const bool tells = false)
    {
        std::vector<Number> made(program.steps.size());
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

        for (u32 i = 0; i < program.steps.size(); ++i)
        {
            const Step& step = program.steps[i];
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
                if (program.built_in[step.a])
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
            case Op::Input: it.word = get(Words, add(numbers, step.a)); break;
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
                // What is asked of the world so far is one thing: that an event is told.
                R_ASSERT2(step.c == world_event, "The video card does not know this function");
                const std::span<const u32> arguments(program.arguments.data() + step.a, step.b);
                if (tells)
                {
                    std::vector<Id> row;
                    for (const u32 argument : arguments.subspan(2))
                        row.push_back(word(argument));
                    const Step& which = program.steps[arguments[1]];
                    tell(truth(arguments[0]), which.op == Op::Constant ? program.constants[which.a] : 0, row);
                }
                break;
            }
            case Op::Answer: R_ASSERT2(false, "The video card does not know this function"); break;
            }
        }
        Result result;
        result.slots.resize(slots);
        for (const Program::Write& write : program.writes)
            result.slots[write.slot] = word(write.step);
        if (program.alive != no_node)
            result.alive = truth(program.alive);
        return result;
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

    struct PageOf
    {
        Id number, ground, living; // in its crowd, its first word, who lives in it
    };

    // Reads the entry of the group and its order or look.
    PageOf open(const u32 ground, const u32 page, const u32 ready)
    {
        const Id entry = get(Entries, add(of_pass(WORD(Pass, first)), m.op(Do::CompositeExtract, m.word, {m_group, 0})));
        m_record = times(m.op(Do::ShiftRightLogical, m.word, {entry, m.bits(entry_page_bits)}), 16);
        const Id in_piece = m.op(Do::BitwiseAnd, m.word, {entry, m.bits(most_pages - 1)});
        const Id number = add(of_record(Orders, page), in_piece);
        const Id first = add(of_record(Orders, ground), times(in_piece, page_words(m_emitter.particle.slots)));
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
        const bool mortal = living && living->alive != no_node;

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
            for (const Program::Write& write : living->writes)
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

        const bool mortal = birth.program->alive != no_node;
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

    std::vector<u32> finish() { return m.finish(page_lanes); }

public:
    Writer(const Effect& effect, const u32 emitter)
        : m_effect(effect), m_emitter(effect.emitters[emitter]), m_listeners(listeners_of(effect, emitter))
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
    std::vector<u32> stage(const u32 number)
    {
        go_over(&m_emitter.stages[number].program, nullptr, false);
        return finish();
    }

    std::vector<u32> look(const u32 number)
    {
        const Renderer& renderer = m_emitter.renderers[number];
        const bool sorted = is_sorted(renderer);
        const PageOf page = open(WORD(Look, ground), WORD(Look, page), WORD(Look, ready));
        const Id is_living = below(m_lane, page.living);
        const std::span<const Cell> cells = cells_of(renderer.shown);
        const Id seen = m.variable(m.truth), key = m.variable(m.word);
        m.store(seen, m.yes_or_no(false));
        std::vector<Id> packed(cells_in_record);
        for (u32 i = 0; i < cells_in_record; ++i)
            if (cells[i].what != Cell::Nothing)
                packed[i] = m.variable(m.word);

        m.when(is_living, [&] {
            std::vector<Id> read(m_emitter.particle.slots);
            const auto attribute = [&](const u32 slot) { return read[slot] ? read[slot] : read[slot] = get(Ground, column(page, slot, m_lane)); };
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
            for (u32 side = 0; side < 6; ++side)
                inside = both(inside, m.op(Do::FOrdLessThanEqual, m.truth, {behind, before(side * 4)}));
            m.store(seen, inside);
            if (sorted)
            {
                const Id depth = m.math(Math::FMax, m.number, {before(WORD(View, way)), m.real(0)});
                const Id near_first = m.op(Do::ShiftRightLogical, m.word, {as_word(depth), m.bits(31 - depth_bits)});
                m.store(key, subtract(m.bits((1u << depth_bits) - 2), least(near_first, m.bits((1u << depth_bits) - 2))));
            }
            const Id pair = m.type(Do::TypeVector, {m.number, 2});
            for (u32 i = 0; i < cells_in_record; ++i)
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
std::vector<u32> make_life(const Effect& effect, const u32 emitter) { return Writer(effect, emitter).life(); }
std::vector<u32> make_birth(const Effect& effect, const u32 emitter, const u32 handler) { return Writer(effect, emitter).birth(handler); }
std::vector<u32> make_stage(const Effect& effect, const u32 emitter, const u32 stage) { return Writer(effect, emitter).stage(stage); }
std::vector<u32> make_look(const Effect& effect, const u32 emitter, const u32 renderer) { return Writer(effect, emitter).look(renderer); }
} // namespace effects::card

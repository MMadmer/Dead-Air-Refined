// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Goes through the statements of a stage and writes down in a graph what they compute.
#pragma once

#include "Library.h"

#include "xrEffects/Program/Graph.h"
#include "xrEffects/Program/Value.h"

#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <set>

namespace effects
{
class Script
{
public:
    static constexpr u32 nobody_hears = ~0u;
    struct Emission
    {
        std::string event;
        std::vector<NamedValue> fields;
    };
    // What is asked of the cells of a grid, or poured into them.
    struct CellsAsk
    {
        enum class How : u8
        {
            Beside, // of the one so many cells away
            At,     // of the one with these coordinates
            Sample, // between those round a place; with an amount, that held between the least and the greatest of them
            Pour,   // at a place
        } how;
        std::string grid, name;    // none for the cells' own grid
        std::array<Node, 3> place; // whole numbers, or metres
        std::string edge;          // what there is past the last cell; none for what the grid says itself
        std::optional<Value> amount;
        Node asked;
        Place at;
    };
    // What stands around the statements: where names come from and where the rest goes.
    struct Surroundings
    {
        // What a name is when the stage begins; nothing for one that does not exist.
        std::function<std::optional<Value>(const std::string& name)> first;
        // Such a value it has from the beginning on, unless something gives it another before.
        std::function<void(const std::string& name, const Value& value)> begins;
        // The full name of what is called `emitter.x` and the like.
        std::function<std::string(std::string_view name)> full = [](const std::string_view name) { return std::string(name); };
        std::function<bool(std::string_view name)> may_write = [](std::string_view) { return true; };
        std::function<Node()> seed;        // of the numbers `random` gives here
        std::function<Node()> steady_seed; // of those that stay the same for a particle's whole life
        std::function<void(const Value& count, const Value& first, const Value& every, const Value& group)> spawn;
        std::function<u32(const Emission& emission)> event; // its number, or nobody_hears
        // The number of an effect or a sound that is played, and what is given to its own numbers.
        std::function<u32(std::string_view name, bool is_sound, std::vector<std::string> gives)> child;
        std::function<std::optional<std::string>(const CellsAsk& ask, Value& answer)> cells; // answers what is wrong
        std::function<bool(std::string_view name)> written;  // whether a stage before this one has given it another value
        std::set<std::string, std::less<>> spaces;           // the names an emitter's values may be read under
        std::string stage;                                   // particle.update, ...: where modules are asked whether they may stand
    };

    using Values = std::map<std::string, Value, std::less<>>;
    struct Given
    {
        std::string_view name; // empty for one given by its place
        const Expression* value;
    };

private:
    struct Lost
    {};
    // The stage is given up as a whole, however deep the end of its means was met.
    struct Endless
    {};
    struct Frame
    {
        Values locals;
        std::string file;
        std::optional<Value> returned;
        bool returns = false; // whether `return` may stand here
        // Of each brace that is open, the names begun in it and what they were outside.
        std::vector<std::map<std::string, std::optional<Value>, std::less<>>> begun;
    };
    class Open;
    class Braces;

    Graph& g;
    const Library& m_library;
    std::vector<Problem>& m_problems;
    Surroundings m_around;
    Values m_first; // what the names were
    Values m_now;
    std::deque<Frame> m_frames; // what stands in one is pointed at while others come and go
    Node m_asked; // who the statements are carried out for
    Node m_alive;
    u32 m_draws = 0;
    u32 m_depth = 0;
    u32 m_done = 0; // statements
    bool m_is_endless = false;
    std::set<std::string, std::less<>> m_called;

    friend struct Builtins;

    void report(Place place, std::string text);
    [[noreturn]] void wrong(Place place, std::string text);
    [[noreturn]] void endless(Place place, std::string text);
    void begin_value(const std::string& name, Value value);
    Value name(const Expression& expression);
    Value literal(const Expression& expression);
    Value call(const Expression& expression);
    Value call_function(const Function& function, const Expression& expression);
    Value sample(const Expression& expression);
    Value ask_world(u32 function, const Expression& expression);
    Value curve(const Expression& expression);
    Value member(const Value& value, std::string_view name, Place place);
    Value draw(const Value& least, const Value& most, bool steady, u32 channel, Place place);

    void assign(const Statement& statement);
    template <typename Body>
    void under(Node condition, Place place, Body&& body);
    void call_module(const Expression& call_of, Place place);
    void branch(const Statement& statement);
    void branch(Node condition, const Statements& yes_side, const Statements& no_side, Place place);
    void loop(const Statement& statement);
    void emit(const Expression& expression);
    Value play(const Expression& expression);
    Value ask_cells(const Expression& expression);
    void take_inputs(const std::vector<Input>& inputs, std::span<const Given> given, Place place, std::string_view whose, Frame& frame);
    static std::vector<Given> given_of(const std::vector<Argument>& arguments);
    void one(const Statement& statement);
    void merge(Node condition, const Values& yes, const Values& no, Values& into, Place place);
    Value merged(Node condition, const std::string& name, Value yes, Value no, Place place);
    Node asked() const { return g.both(m_asked, m_alive); }

public:
    Script(Graph& graph, const Library& library, std::vector<Problem>& problems, Surroundings around, std::string file);

    Graph& graph() { return g; }
    Surroundings& around() { return m_around; }

    void run(const Statements& statements);
    // Only for whom the condition holds.
    void run_for(Node condition, const Statements& statements, Place place);
    // A module of the library that is called without anybody having written it.
    void run_module(std::string_view name, std::span<const Given> given = {});
    bool has_called(std::string_view module) const { return m_called.contains(module); }
    // By its full name.
    bool has_written(std::string_view name) const;

    Value value(const Expression& expression);
    std::optional<Value> value_or_problem(const Expression& expression);

    std::optional<Value> read(const std::string& full_name);
    void write(const std::string& full_name, Value value);
    // What has another value than it had, or had none.
    std::vector<std::string> written() const;
    const Values& all() const { return m_now; }
    // Tells an event to those of the particles the condition holds for.
    void tell(const std::string& event, Node whom, std::vector<NamedValue> fields);

    Node alive() const { return m_alive; }
    void kill(Node whom) { m_alive = g.without(m_alive, whom); }

    // Values out of values.
    Value number(float value) const;
    Value whole(s32 value) const;
    Value truth(bool value) const;
    Value of(Node node, Kind kind) const;
    bool is_whole(Node node) const;
    std::optional<Value> converted(const Value& value, Type type) const;
    // The type both numbers can have.
    Type common(const Value& a, const Value& b) const;
    Value need(const Value& value, Type type, Place place, std::string_view what);
    Value binary(std::string_view sign, Value a, Value b, Place place);
    Value choose(Node condition, const Value& yes, const Value& no) const;
    Value lerp(const Value& a, const Value& b, Node t) const;
    static bool same(const Value& a, const Value& b);
};
} // namespace effects

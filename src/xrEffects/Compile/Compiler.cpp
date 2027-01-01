// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Compiler.h"
#include "Script.h"
#include "Store.h"

#include "xrEffects/Card/Kernels.h"
#include "xrEffects/Effect/Silent.h"
#include "xrEffects/Program/Functions.h"
#include "xrEffects/Program/Tables.h"
#include "xrEffects/Program/World.h"

#include <algorithm>
#include <bit>
#include <format>
#include <ranges>
#include <set>

namespace effects
{
namespace
{
constexpr u32 most_rounds = 12;
constexpr u32 most_users = 64;
constexpr std::string_view automatic_events[]{"birth", "death"};

constexpr std::string_view effect_settings[]{"most", "yields", "distance", "fade", "budget", "warm", "warm_tick", "tick", "culled",
    "hidden", "unseen", "seed", "kind", "margin", "lod"};
constexpr std::string_view emitter_settings[]{"target", "space", "most", "interpolate", "ages", "motion", "quality", "bounds",
    "levels", "ticks", "most_near"};
constexpr std::string_view grid_settings[]{"target", "space", "cells", "extent", "edge", "precision", "quality", "lasts", "halves", "at"};
// Of renderers: of all, and of those that are named, apart from what their modules take.
struct RendererSetting
{
    std::string_view name, of;
};
constexpr RendererSetting renderer_settings[]{{"by", ""}, {"near", ""}, {"far", ""}, {"unseen", ""}, {"reach", ""},
    {"texture", "sprites ribbon decal sheet"}, {"shader", "sprites ribbon decal sheet"}, {"soft", "sprites ribbon decal sheet"},
    {"frames", "sprites ribbon decal sheet"}, {"blended", "sprites ribbon decal sheet"}, {"cull", "sprites ribbon sheet"}, {"sort", "sprites mesh"},
    {"shape", "ribbon"}, {"turns", "ribbon"}, {"steps", "ribbon"}, {"mapped", "ribbon"}, {"tiles", "ribbon"},
    {"models", "mesh"}, {"motions", "mesh"}, {"largest", "mesh"},
    {"edges", "volume"}, {"detail", "volume"}, {"detail_size", "volume"}, {"detail_rise", "volume"}, {"lobe", "volume"}, {"brightest", "volume"},
    {"crisp", "volume"}, {"warms", "volume"}, {"surface", "volume"}, {"absorb", "volume"}, {"milky", "volume"}};
// Settings that are one of a few words.
constexpr std::pair<std::string_view, std::array<std::string_view, 4>> words[]{{"yields", {"farthest", "oldest"}}, {"culled", {"stop", "remove", "sleep"}},
    {"hidden", {"play", "stop", "remove", "sleep"}}, {"target", {"processor", "card"}}, {"space", {"world", "local"}}, {"motion", {"solved", "none"}},
    {"edge", {"clamp", "wrap", "nothing"}}, {"sort", {"depth", "none"}}, {"cull", {"none", "front", "back"}}, {"shape", {"plane", "cross", "tube"}},
    {"mapped", {"whole", "metre", "given"}}};
constexpr u32 most_cells = 1u << 21;
// Of a particle, what the player writes.
constexpr std::string_view told_names[]{"particle.behind", "particle.level", "particle.signals", "particle.signal_place", "particle.signal_power"};

bool begins(const std::string_view name, const std::string_view with) { return name.starts_with(with); }
std::string_view after_point(const std::string_view name) { return name.substr(name.find('.') + 1); }
bool is_told(const std::string_view name) { return std::ranges::find(told_names, name) != std::end(told_names); }

// A stage written down.
struct Written
{
    // A question to the cells of a grid and what of them it is about.
    struct Asked
    {
        Node call;
        u32 grid;
        std::string name;
    };

    std::unique_ptr<Graph> graph;
    std::unique_ptr<Script> script;
    std::unique_ptr<std::vector<Asked>> asked;
};

struct HandlerDraft
{
    const Block* text;
    Handler made;
    Written spawn;
};

struct RendererDraft
{
    const Block* text;
    Renderer made;
    Written show;
};

// What values begin with where nobody gives them another, as numbers of no graph.
using Beginnings = std::map<std::string, std::pair<Type, std::array<u32, 4>>>;

// What a stage of a particle's reads of the others it meets, and how the stage is written.
struct PassDraft
{
    const Block* text;
    std::vector<std::string> links; // names of the particle's own numbers
    Written written;
    Layout met; // of those that are linked, behind the particle's own slots
};

struct EmitterDraft
{
    // What it says itself and what it has from the one it is made after.
    std::vector<const Block*> stages;
    std::vector<const Property*> properties;

    Emitter made;
    Store particle;
    bool interpolated = true, ages = true, moves = true;
    Written spawn, update;
    std::vector<PassDraft> passes;
    std::vector<HandlerDraft> handlers;
    std::vector<RendererDraft> renderers;
    std::vector<const Block*> signals;
    std::map<std::string, Place> asked; // written as agent.x: the game reads and writes them, so they are kept whatever is done with them here
    std::map<std::string, std::set<std::string>, std::less<>> told; // of births and deaths, what somebody reads
    std::set<std::string> read_by_others; // of the particles, by the stages of other emitters
    std::set<std::string> read_past_edge; // of the cells, where there is nothing
    Beginnings beginnings;
    u32 spawners = 0;
};

Node constant(Graph& g, const Kind kind, const u32 bits)
{
    return kind == Kind::Float ? g.number(std::bit_cast<float>(bits)) : kind == Kind::Int ? g.whole(s32(bits)) : g.truth(bits != 0);
}

Value value_of(Graph& g, const Standard& standard)
{
    Value made;
    made.type = standard.type;
    for (u32 i = 0; i < standard.type.width; ++i)
        made.parts[i] = standard.type.kind == Kind::Float ? g.number(standard.value[i])
            : standard.type.kind == Kind::Int             ? g.whole(s32(standard.value[i]))
                                                          : g.truth(standard.value[i] != 0);
    return made;
}

// What of a value is the same for all; nothing when a part of it is not.
std::optional<std::array<u32, 4>> bits_of(const Graph& g, const Value& value)
{
    std::array<u32, 4> bits{};
    for (u32 i = 0; i < value.type.width; ++i)
    {
        if (!g.is_constant(value.parts[i]))
            return {};
        bits[i] = g[value.parts[i]].a;
    }
    return bits;
}

// The slots the nodes are made of.
template <typename Attribute, typename Input>
void leaves(const Graph& g, const std::vector<Node>& roots, Attribute&& attribute, Input&& input, const std::function<void(Node call)>& call = {})
{
    std::vector<bool> live(g.codes().size());
    for (const Node root : roots)
        if (root != no_node)
            live[root] = true;
    for (Node node = Node(live.size()); node--;)
    {
        if (!live[node])
            continue;
        const Code& code = g[node];
        const u32 operands = operands_of(code.op);
        if (operands > 0 || code.op == Op::Answer)
            live[code.a] = true;
        if (operands > 1)
            live[code.b] = true;
        if (operands > 2)
            live[code.c] = true;
        if (code.op == Op::Call)
        {
            for (const Node argument : g.arguments_of(code))
                live[argument] = true;
            if (call)
                call(node);
        }
        if (code.op == Op::Attribute)
            attribute(code.a);
        else if (code.op == Op::Input)
            input(code.a);
    }
}

void add_parts(std::vector<Node>& roots, const Value& value)
{
    roots.insert(roots.end(), value.parts.begin(), value.parts.begin() + value.type.width);
}

void add_deeds(std::vector<Node>& roots, const Graph& g)
{
    for (Node node = 0; node < g.codes().size(); ++node)
        if (g[node].impure)
            roots.push_back(node);
}

class Compiler
{
    const Block& m_text;
    const std::string& m_file;
    const Library& m_library;
    std::vector<Problem>& m_problems;

    std::unique_ptr<Effect> m_made = std::make_unique<Effect>();
    Store m_instance;
    Beginnings m_beginnings;
    std::vector<EmitterDraft> m_emitters;
    Written m_start, m_update;
    std::set<std::string, std::less<>> m_spaces{"particle", "agent", "signal", "emitter", "system", "user", "engine", "transient", "spawn", "event", "record", "other", "cell", "stage"};

    void problem(const Place place, std::string text, const bool warning = false)
    {
        m_problems.push_back({place.file ? *place.file : m_file, place, std::move(text), warning});
    }

    // ----------------------------------------------------------------------------------------------------- Settings

    std::optional<Setting> setting(const Expression& expression)
    {
        Graph graph(Target::Processor);
        Script script(graph, m_library, m_problems, {.first = [](const std::string&) { return std::nullopt; }}, m_file);
        const auto value = script.value_or_problem(expression);
        if (!value)
            return {};
        Setting made;
        if (value->is_symbol())
        {
            made.text = value->symbol;
            return made;
        }
        for (u32 i = 0; i < value->type.width; ++i)
        {
            if (!graph.is_constant(value->parts[i]))
            {
                problem(expression.place, "a plain value is needed here");
                return {};
            }
            made.number[i] = value->type.kind == Kind::Float ? graph.value_of(value->parts[i])
                : value->type.kind == Kind::Int               ? float(graph.whole_of(value->parts[i]))
                                                              : float(graph.truth_of(value->parts[i]));
        }
        made.width = value->type.width;
        return made;
    }

    void keep(Settings& settings, const Property& property, const Setting& value)
    {
        if (const auto known = std::ranges::find(words, property.name, [](const auto& word) { return word.first; });
            known != std::end(words) && (value.width || value.text.empty() || !std::ranges::contains(known->second, value.text)))
        {
            std::string all;
            for (const std::string_view word : known->second)
                if (!word.empty())
                    all += (all.empty() ? "" : ", ") + std::string(word);
            problem(property.place, std::format("'{}' is one of: {}", property.name, all));
        }
        settings.set(property.name, value);
    }

    void keep_of_effect(Settings& settings, const Property& property, const Setting& value)
    {
        if (std::ranges::find(effect_settings, property.name) == std::end(effect_settings))
            problem(property.place, std::format("an effect has no '{}'", property.name));
        keep(settings, property, value);
    }

    void read_kind()
    {
        m_made->kind = m_made->settings.text("kind");
        if (m_made->kind.empty())
            return;
        const Block* const kind = m_library.kind(m_made->kind);
        if (!kind)
            return problem(m_text.place, std::format("there is no kind '{}'", m_made->kind));
        for (const Property& property : kind->properties)
            if (const auto value = setting(*property.value))
                keep_of_effect(m_made->kind_settings, property, *value);
    }

    void read_settings()
    {
        m_made->name = m_text.name;
        const Property* warm = nullptr;
        for (const Property& property : m_text.properties)
        {
            // warm = user.lived: whoever plays it tells.
            if (property.name == "warm" && property.value->kind == Expression::Kind::Name && begins(property.value->text, "user."))
            {
                warm = &property;
                continue;
            }
            const auto made = setting(*property.value);
            if (!made)
                continue;
            if (!begins(property.name, "user."))
            {
                keep_of_effect(m_made->settings, property, *made);
                continue;
            }
            User& user = m_made->users.emplace_back();
            user.name = property.name;
            if (!made->width)
            {
                problem(property.place, "what the game may set is a number or a vector");
                continue;
            }
            const bool truth = property.value->kind == Expression::Kind::Truth;
            const bool whole = property.value->kind == Expression::Kind::Call && property.value->text == "int";
            user.type = {truth ? Kind::Truth : whole ? Kind::Int : Kind::Float, made->width};
            for (u32 i = 0; i < made->width; ++i)
                user.value[i] = truth ? std::bit_cast<float>(made->number[i] != 0 ? ~0u : 0u) : whole ? std::bit_cast<float>(s32(std::clamp(made->number[i], -2147483648.f, 2147483520.f))) : made->number[i];
        }
        if (warm)
        {
            const auto told = std::ranges::find(m_made->users, warm->value->text, &User::name);
            if (told == m_made->users.end() || told->type != types::number)
                problem(warm->place, std::format("there is no number '{}'", warm->value->text));
            else
                m_made->warm = u32(told - m_made->users.begin());
        }
        if (m_made->users.size() > most_users)
            problem(m_text.place, std::format("an effect has {} values of the game's at most", most_users));
    }

    // An agent is a particle that stays.
    static bool is_of_particles(const std::string_view kind, const std::string_view stage)
    {
        return (begins(kind, "particle.") || begins(kind, "agent.") || begins(kind, "cell.")) && after_point(kind) == stage;
    }

    // levels = (20, 60, 150), ticks = (1, 2, 4, 8), most_near = (300, 1000)
    void read_levels(EmitterDraft& draft)
    {
        Emitter& made = draft.made;
        Levels& levels = made.levels;
        if (const Setting* const ends = made.settings.find("levels"))
        {
            levels.count = std::min(u32(ends->width) + 1, Levels::most_levels);
            const Setting* const ticks = made.settings.find("ticks");
            const Setting* const most = made.settings.find("most_near");
            for (u32 i = 0; i < levels.count; ++i)
            {
                levels.ends[i] = i + 1 < levels.count ? ends->number[i] : flt_max;
                levels.every[i] = u32(std::clamp(ticks && i < ticks->width ? ticks->number[i] : float(1u << i), 1.f, 60.f));
                levels.most[i] = u32(std::max(most && i < most->width ? most->number[i] : 0.f, 0.f));
            }
        }
        for (const Block* const signal : draft.signals)
            made.signals.push_back(signal->name);
        if (made.signals.size() > 32)
            problem(draft.signals.back()->place, "an emitter has 32 signals at most");
        if (made.target == Target::Card && (levels.count > 1 || !made.signals.empty()))
            problem(m_text.place, std::format("'{}' lives on the video card, where there are no levels and no signals", made.name));
    }

    // stage smoke (after = heat): among those there are already.
    std::vector<PassDraft>::iterator place_of_pass(EmitterDraft& draft, const Block& stage)
    {
        for (const Property& property : stage.properties)
        {
            if (property.name != "before" && property.name != "after")
                continue;
            const auto found = std::ranges::find_if(draft.passes, [&](const PassDraft& known) { return property.value && known.text->name == property.value->text; });
            if (found != draft.passes.end())
                return property.name == "after" ? found + 1 : found;
            problem(property.place, "there is no such stage here");
        }
        return draft.passes.end();
    }

    // The blocks of an emitter, after those of the one it is like.
    void take_emitter(const Block& text, EmitterDraft& draft, const u32 depth)
    {
        const size_t like = text.name.find(" like ");
        if (like != text.name.npos && depth < 8)
        {
            if (const Block* const model = m_library.model_of(text))
                take_emitter(*model, draft, depth + 1);
            else
                problem(text.place, std::format("there is no {} '{}'", text.kind, text.name.substr(like + 6)));
        }
        const bool is_grid = text.kind == "grid";
        for (const Property& property : text.properties)
        {
            std::erase_if(draft.properties, [&](const Property* known) { return known->name == property.name; });
            draft.properties.push_back(&property);
        }
        constexpr std::pair<std::string_view, Shown> kinds[]{{"sprites", Shown::Sprites}, {"ribbon", Shown::Ribbon}, {"mesh", Shown::Mesh},
            {"light", Shown::Light}, {"decal", Shown::Decal}, {"volume", Shown::Volume}, {"sheet", Shown::Sheet}};
        const auto of_text = [&](const auto& known) { return std::ranges::any_of(text.blocks, [&](const Block& own) { return &own == known.text; }); };
        for (const Block& block : text.blocks)
        {
            if (const auto shown = std::ranges::find(kinds, block.kind, [](const auto& k) { return k.first; }); shown != std::end(kinds))
            {
                // One of the same name takes the place of the model's.
                std::erase_if(draft.renderers, [&](const RendererDraft& known) { return known.text->kind == block.kind && known.text->name == block.name && !of_text(known); });
                RendererDraft& renderer = draft.renderers.emplace_back();
                renderer.text = &block;
                renderer.made.shown = shown->second;
            }
            else if (block.kind == "stage")
            {
                const auto model = std::ranges::find_if(draft.passes, [&](const PassDraft& known) {
                    return !block.name.empty() && known.text->kind == block.kind && known.text->name == block.name && !of_text(known);
                });
                if (model != draft.passes.end())
                    model->text = &block;
                else
                    draft.passes.insert(place_of_pass(draft, block), {&block});
            }
            // What is done to the cells is done pass by pass.
            else if (is_grid && block.kind == "cell.update")
                draft.passes.push_back({&block});
            else if (is_grid ? block.kind == "cell.spawn" || begins(block.kind, "emitter.") : begins(block.kind, "cell."))
            {
                if (is_grid)
                    draft.stages.push_back(&block);
                else
                    problem(block.place, "an emitter has particles, only a grid has cells");
            }
            else if (is_grid)
                problem(block.place, std::format("a grid has no '{}'", block.kind));
            else if (block.kind == "on")
                draft.handlers.push_back({&block, {}, {}});
            else if (block.kind == "signal")
            {
                std::erase_if(draft.signals, [&](const Block* known) { return known->name == block.name; });
                draft.signals.push_back(&block);
            }
            else if (block.kind == "emitter.spawn" || block.kind == "emitter.update" || is_of_particles(block.kind, "spawn") || is_of_particles(block.kind, "update"))
                draft.stages.push_back(&block);
            else
                problem(block.place, std::format("an emitter has no '{}'", block.kind));
        }
    }

    static std::optional<Grid::Edge> edge_named(const std::string_view name)
    {
        return name == "clamp" ? std::optional(Grid::Edge::Clamp) : name == "wrap" ? std::optional(Grid::Edge::Wrap)
            : name == "nothing" ? std::optional(Grid::Edge::Nothing)
                                : std::nullopt;
    }

    // grid air { cells = (64, 32, 64) extent = (4, 2, 4) edge = nothing ... }, or a flat one: cells = (128, 128) extent = (10, 10)
    void read_grid(EmitterDraft& draft, const Place place)
    {
        Emitter& made = draft.made;
        Grid& grid = made.grid.emplace();
        const Setting* const cells = made.settings.find("cells");
        const Setting* const extent = made.settings.find("extent");
        const u32 width = cells ? cells->width : 0;
        if (width < 2 || width > 3 || !extent || extent->width != width)
            return problem(place, "a grid has 'cells' and 'extent', both of two numbers or of three");
        const bool flat = width == 2;
        grid.shift = flat ? std::array<u32, 3>{3, 0, 3} : std::array<u32, 3>{2, 2, 2};
        u64 count = 1;
        for (u32 i = 0; i < width; ++i)
        {
            const u32 axis = flat ? i * 2 : i, side = 1u << grid.shift[axis];
            grid.bricks[axis] = (u32(std::clamp(cells->number[i], 1.f, 1024.f)) + side - 1) / side;
            grid.cells[axis] = grid.bricks[axis] * side;
            grid.extent[axis] = std::max(extent->number[i], 1e-3f);
            grid.size[axis] = grid.extent[axis] / float(grid.cells[axis]);
            count *= grid.cells[axis];
        }
        if (flat)
            grid.size[1] = 1;
        if (const Setting* const at = made.settings.find("at"); at && at->width != 3)
            problem(place, "a grid is 'at' three numbers of metres from the effect");
        else if (at)
            grid.middle = {at->number[0], at->number[1], at->number[2]};
        if (count > most_cells)
            problem(place, std::format("a grid has {} cells at most, not {}", most_cells, count));
        const std::string_view edge = made.settings.text("edge", "clamp");
        grid.edge = edge_named(edge).value_or(Grid::Edge::Clamp);
        grid.precision = std::clamp(made.settings.number("precision", g_silent_effect->precision), 1.f, 16777216.f);
        made.most = u32(std::min(count, u64(most_cells)));
        draft.interpolated = draft.ages = draft.moves = false;
    }

    void read_emitter(EmitterDraft& draft, const Block& text)
    {
        Emitter& made = draft.made;
        const bool is_grid = text.kind == "grid";
        const std::span<const std::string_view> known = is_grid ? std::span<const std::string_view>(grid_settings) : std::span<const std::string_view>(emitter_settings);
        for (const Property* const property : draft.properties)
        {
            const auto value = setting(*property->value);
            if (!std::ranges::contains(known, property->name))
                problem(property->place, std::format("{} has no '{}'", is_grid ? "a grid" : "an emitter", property->name));
            if (value)
                keep(made.settings, *property, *value);
        }
        made.target = made.settings.text("target", "processor") == "card" ? Target::Card : Target::Processor;
        made.local = made.settings.text("space", "world") == "local";
        made.most = u32(std::clamp(made.settings.number("most", g_silent_effect->most), 1.f, 1e7f));
        draft.interpolated = made.settings.truth("interpolate", true);
        draft.ages = made.settings.truth("ages", true);
        draft.moves = made.settings.text("motion", "solved") != "none";
        if (is_grid)
            read_grid(draft, text.place);
        for (PassDraft& pass : draft.passes)
            made.stages.push_back(read_stage(pass));
        read_levels(draft);
        for (const RendererDraft& renderer : draft.renderers)
            if (renderer.made.shown == Shown::Sheet && (!made.grid || !made.grid->is_flat()))
                problem(renderer.text->place, "a sheet lies over the cells of a flat grid");
            else if (renderer.made.shown == Shown::Volume && (!made.grid || made.grid->is_flat()))
                problem(renderer.text->place, "a volume fills the cells of a grid that is not flat");
        if (made.target == Target::Card)
            for (const RendererDraft& renderer : draft.renderers)
            {
                if (renderer.made.shown == Shown::Light || renderer.made.shown == Shown::Decal)
                    problem(renderer.text->place, "the video card draws sprites, ribbons and meshes of its own particles; lights and decals are made by the processor only");
                else if (!renderer.made.settings.text("motions").empty())
                    problem(renderer.text->place, "the models of the video card's particles stand still; motions are for an emitter of the processor");
            }
    }

    // stage apart (pairs = 2, of = stones, repeat = 4) { ... }
    Stage read_stage(PassDraft& pass)
    {
        Stage made;
        made.name = pass.text->name;
        for (const Property& property : pass.text->properties)
        {
            if (property.name == "link")
            {
                // link = before, link = (before, after): the names of the numbers.
                const auto take = [&](const Expression& name) {
                    if (name.kind == Expression::Kind::Name)
                        pass.links.push_back("particle." + (begins(name.text, "particle.") ? std::string(after_point(name.text)) : name.text));
                    else
                        problem(name.place, "a link is the name of a number of the particle");
                };
                if (property.value->kind == Expression::Kind::Vector)
                    for (const Argument& name : property.value->arguments)
                        take(*name.value);
                else
                    take(*property.value);
                made.meets = Stage::Meets::Linked;
                continue;
            }
            const auto value = setting(*property.value);
            if (!value)
                continue;
            if (property.name == "repeat")
                made.repeats = u32(std::clamp(value->number[0], 0.f, 64.f));
            // levels = 1: only for those that are nearest to the camera.
            else if (property.name == "levels")
                made.levels = u32(std::max(value->number[0], 0.f));
            // pairs = 2: for every other particle within two metres, 0 for all of them.
            else if (property.name == "pairs")
            {
                made.meets = Stage::Meets::Near;
                made.within = std::max(value->number[0], 0.f);
            }
            else if (property.name == "before" || property.name == "after")
                continue; // take_emitter has seen to it
            // The cells see at once what has changed of the others, as in a relaxation in two colours.
            else if (property.name == "in_place")
                made.in_place = value->number[0] != 0;
            // What stays as it is found out in the first tick: where the walls are.
            else if (property.name == "once")
                made.once = value->number[0] != 0;
            else if (property.name != "of")
                problem(property.place, std::format("a stage has no '{}'", property.name));
        }
        if (pass.text->find("pairs") && pass.text->find("link"))
            problem(pass.text->place, "a stage meets those that are near or those that are linked, not both");
        if (pass.text->find("of") && made.meets == Stage::Meets::Nobody)
            problem(pass.text->place, "'of' tells whom a stage meets: it needs 'pairs' or 'link'");
        return made;
    }

    // Whom the stages of an emitter meet, once all emitters are known.
    void find_others(EmitterDraft& draft)
    {
        for (size_t i = 0; i < draft.passes.size(); ++i)
        {
            Stage& stage = draft.made.stages[i];
            const Block& text = *draft.passes[i].text;
            if (stage.in_place && !draft.made.grid)
                problem(text.place, "'in_place' is for the cells of a grid");
            if (stage.meets == Stage::Meets::Nobody)
                continue;
            if (draft.made.grid)
                problem(text.place, "cells ask one another with 'beside', they are not met");
            stage.of = u32(&draft - m_emitters.data());
            const Property* const of = text.find("of");
            const auto given = of ? setting(*of->value) : std::nullopt;
            if (!given)
                continue;
            const EmitterDraft* const other = emitter_named(given->text);
            if (!other)
            {
                problem(of->place, std::format("there is no emitter '{}'", given->text));
                continue;
            }
            stage.of = u32(other - m_emitters.data());
            if (other->made.grid)
                problem(of->place, std::format("'{}' is a grid: its cells are asked with 'sample'", given->text));
            if (other->made.target != draft.made.target)
                problem(of->place, std::format("'{}' and '{}' run at different places, one cannot meet the other", given->text, draft.made.name));
            if (other->made.local != draft.made.local)
                problem(of->place, std::format("'{}' and '{}' are not in one space", given->text, draft.made.name));
        }
    }

    // on hit of sparks (count = 4, chance = 0.5) { ... }
    void read_handler(EmitterDraft& draft, HandlerDraft& handler)
    {
        const std::string_view name = handler.text->name;
        const size_t of = name.find(" of ");
        handler.made.event = name.substr(0, of);
        const std::string_view source = of == name.npos ? std::string_view(draft.made.name) : name.substr(of + 4);
        if (source != "world")
        {
            for (u32 i = 0; i < m_emitters.size(); ++i)
                if (m_emitters[i].made.name == source)
                    handler.made.emitter = i;
            if (handler.made.emitter == no_slot)
                problem(handler.text->place, std::format("there is no emitter '{}'", source));
            else if (m_emitters[handler.made.emitter].made.grid)
                problem(handler.text->place, "the cells of a grid tell of nothing");
            else if (m_emitters[handler.made.emitter].made.target != draft.made.target)
                problem(handler.text->place, std::format("'{}' and '{}' run at different places, one cannot hear the other", source, draft.made.name));
        }
        else if (!m_library.channel(handler.made.event))
            problem(handler.text->place, std::format("there is no channel '{}'", handler.made.event));
        const auto whole = [&](const std::string_view property, const float otherwise) {
            const Property* const given = handler.text->find(property);
            const auto value = given ? setting(*given->value) : std::nullopt;
            return value ? *value : Setting{{}, {otherwise, otherwise}, 1};
        };
        const Setting count = whole("count", 1);
        handler.made.least = u32(std::max(count.number[0], 0.f));
        handler.made.most = u32(std::max(count.width > 1 ? count.number[1] : count.number[0], count.number[0]));
        handler.made.chance = whole("chance", 1).number[0];
    }

    // The names of a space that statements read, in the modules they call as well.
    void names_in(const Expression* expression, const std::string_view space, std::set<std::string>& found, std::set<const void*>& seen) const
    {
        if (!expression)
            return;
        if (expression->kind == Expression::Kind::Name && begins(expression->text, space))
        {
            const std::string_view name = after_point(expression->text);
            found.emplace(name.substr(0, name.find('.')));
        }
        for (const Argument& argument : expression->arguments)
            names_in(argument.value.get(), space, found, seen);
        for (const Expression::Key& key : expression->keys)
            names_in(key.value.get(), space, found, seen);
        if (expression->kind != Expression::Kind::Call)
            return;
        if (const Module* const module = m_library.module(expression->text); module && seen.insert(module).second)
        {
            for (const Input& input : module->inputs)
                names_in(input.value.get(), space, found, seen);
            names_in(module->code, space, found, seen);
        }
        if (const Function* const function = m_library.function(expression->text); function && seen.insert(function).second)
            names_in(function->code, space, found, seen);
    }
    void names_in(const Statements& statements, const std::string_view space, std::set<std::string>& found, std::set<const void*>& seen) const
    {
        for (const Statement& statement : statements)
        {
            names_in(statement.value.get(), space, found, seen);
            names_in(statement.end.get(), space, found, seen);
            names_in(statement.condition.get(), space, found, seen);
            names_in(statement.body, space, found, seen);
            names_in(statement.otherwise, space, found, seen);
        }
    }

    // The agent.x that the emitter's own blocks speak of.
    void find_asked(EmitterDraft& e) const
    {
        std::set<const void*> seen;
        const auto within = [&](const auto& self, const Statements& statements) -> void {
            for (const Statement& statement : statements)
            {
                if (statement.kind == Statement::Kind::Assign && begins(statement.target, "agent."))
                {
                    const std::string_view name = after_point(statement.target);
                    e.asked.emplace(name.substr(0, name.find('.')), statement.place);
                }
                self(self, statement.body);
                self(self, statement.otherwise);
            }
        };
        const auto look = [&](const Block& block) {
            within(within, block.statements);
            std::set<std::string> read;
            names_in(block.statements, "agent.", read, seen);
            for (const std::string& name : read)
                e.asked.emplace(name, block.place);
        };
        for (const auto& blocks : {e.stages, e.signals})
            for (const Block* const block : blocks)
                look(*block);
        for (const PassDraft& pass : e.passes)
            look(*pass.text);
        for (const HandlerDraft& handler : e.handlers)
            look(*handler.text);
        // By its place a page has its level.
        if (e.made.levels.count > 1)
            e.asked.emplace("position", Place{});
    }

    // -------------------------------------------------------------------------------------------------------- Names

    template <typename Leaf>
    static Value kept(Graph& g, const Store::Entry& entry, Leaf&& leaf)
    {
        Value made;
        made.type = entry.type;
        for (u32 i = 0; i < entry.type.width; ++i)
            made.parts[i] = entry.fixed ? constant(g, entry.type.kind, entry.bits[i]) : leaf(entry.slot + i, entry.type.kind);
        return made;
    }

    static std::function<void(const std::string&, const Value&)> keeping(Graph& g, Beginnings& beginnings, Store& store)
    {
        return [&](const std::string& name, const Value& value) {
            auto& [type, bits] = beginnings[name];
            type = value.type;
            for (u32 i = 0; i < type.width; ++i)
                bits[i] = g[value.parts[i]].a;
            store.declare(name, type);
        };
    }

    static void begin_with(Script& s, const Beginnings& beginnings)
    {
        for (const auto& [name, start] : beginnings)
            if (!s.all().contains(name))
            {
                Value value;
                value.type = start.first;
                for (u32 i = 0; i < value.type.width; ++i)
                    value.parts[i] = constant(s.graph(), value.type.kind, start.second[i]);
                s.write(name, std::move(value));
            }
    }

    // emitter.x, system.x, engine.x and user.x, and those of another emitter by its name.
    static const Standard* standard_of_instance(const std::string_view name)
    {
        if (begins(name, "engine.") || begins(name, "system."))
            return find_standard(name);
        return find_standard(std::format("emitter.{}", after_point(name)));
    }

    const EmitterDraft* emitter_named(const std::string_view name) const
    {
        const auto found = std::ranges::find(m_emitters, name, [](const EmitterDraft& e) { return std::string_view(e.made.name); });
        return found == m_emitters.end() ? nullptr : &*found;
    }

    std::optional<Store::Entry> instance_entry(const std::string& name)
    {
        if (const Store::Entry* const known = m_instance.find(name))
            return *known;
        if (begins(name, "user."))
        {
            const auto user = std::ranges::find(m_made->users, name, &User::name);
            return user == m_made->users.end() ? std::nullopt : std::optional(m_instance.declare(name, user->type));
        }
        if (name == "stage.turn")
            return m_instance.declare(name, types::whole);
        const Standard* const standard = standard_of_instance(name);
        return standard ? std::optional(m_instance.declare(name, standard->type)) : std::nullopt;
    }

    // Where the effect stands, as its particles see it.
    std::optional<Value> place_of(Graph& g, const std::string& name, const std::function<std::optional<Value>(const std::string&)>& read) const
    {
        const EmitterDraft* const emitter = emitter_named(std::string_view(name).substr(0, name.find('.')));
        if (!emitter)
            return {};
        const std::string_view what = after_point(name);
        if (const auto& grid = emitter->made.grid; grid && (what == "cells" || what == "cell_size" || what == "extent"))
        {
            Value made;
            made.type = types::vec3;
            for (u32 i = 0; i < 3; ++i)
                made.parts[i] = g.number(what == "cells" ? float(grid->cells[i]) : what == "extent" ? grid->extent[i] : grid->size[i]);
            return made;
        }
        if (what == "space")
        {
            Value made;
            made.symbol = emitter->made.local ? "local" : "world";
            return made;
        }
        if (what != "position" && what != "rotation" && what != "scale" && what != "velocity")
            return {};
        const std::string engine = std::format("engine.{}", what);
        return emitter->made.local ? value_of(g, *find_standard(engine)) : read(engine);
    }

    // What the instance's names are in a program of particles. At a birth it is what they were at that moment of the tick.
    std::optional<Value> instance_for_particles(Graph& g, const std::string& name, const std::function<Value()>& moment)
    {
        const auto read = [&](const std::string& of) -> std::optional<Value> {
            const auto entry = instance_entry(of);
            if (!entry)
                return {};
            const auto leaf = [&](const u32 slot, const Kind kind) { return g.input(slot, kind); };
            Value now = kept(g, *entry, leaf);
            const bool changes = entry->type.kind == Kind::Float && !entry->fixed && of != "engine.dt" && !begins(of, "engine.camera");
            if (!moment || !changes)
                return now;
            const Store::Entry before = m_instance.declare("before." + of, entry->type);
            const Value then = kept(g, before, leaf);
            const Node t = moment().parts[0];
            for (u32 i = 0; i < now.type.width; ++i)
                now.parts[i] = g.add(then.parts[i], g.multiply(g.subtract(now.parts[i], then.parts[i]), t));
            return now;
        };
        if (auto place = place_of(g, name, read))
            return place;
        return read(name);
    }

    static u32 born_slot(Layout& born, const std::string& name, const Type type) { return born.add(name, type).slot; }

    // -------------------------------------------------------------------------------------------- Stages of particles

    // Where a number of the emitter's particles is kept: from its first mention on.
    static const Store::Entry* kept_there(EmitterDraft& e, const std::string& name)
    {
        if (const Store::Entry* const entry = e.particle.find(name))
            return entry;
        // It is what it was at the birth, or belongs to it: particle.initial.x, particle.previous.x.
        const std::string own = begins(name, "particle.initial.") ? "particle." + name.substr(17)
            : begins(name, "particle.previous.")                  ? "particle." + name.substr(18)
                                                                  : name;
        const auto at_birth = e.spawn.script ? e.spawn.script->read(own) : std::nullopt;
        if (!at_birth)
            return nullptr;
        e.particle.declare(name, at_birth->type);
        if (own != name && !e.particle.find(own))
            e.particle.declare(own, at_birth->type);
        return e.particle.find(name);
    }

    // ------------------------------------------------------------------------------------------------------ Grids

    // Which cell it is, and where its middle is: both follow from its number.
    static Value index_of_cell(Script& s, const Grid& grid)
    {
        Graph& g = s.graph();
        const Node id = s.read("particle.id")->parts[0];
        const auto lane = [&](const u32 axis, const u32 behind) {
            return g.to_float(g.both(g.shift_right(id, behind), g.whole((1 << grid.shift[axis]) - 1)));
        };
        const Node page = g.to_float(g.shift_right(id, 6));
        const auto divided = [&](const Node whole, const u32 by) { return g.floor(g.multiply(g.add(whole, g.number(0.5f)), g.number(1 / float(by)))); };
        const auto rest = [&](const Node whole, const Node times, const u32 by) { return g.subtract(whole, g.multiply(times, g.number(float(by)))); };
        const Node row = divided(page, grid.bricks[0]), layer = divided(row, grid.bricks[1]);
        const std::array<Node, 3> brick{rest(page, row, grid.bricks[0]), rest(row, layer, grid.bricks[1]), layer};
        Value made;
        made.type = types::vec3;
        for (u32 axis = 0, behind = 0; axis < 3; behind += grid.shift[axis++])
            made.parts[axis] = grid.shift[axis] ? g.add(g.multiply(brick[axis], g.number(float(1u << grid.shift[axis]))), lane(axis, behind)) : g.number(0);
        return made;
    }
    static Value place_of_cell(Script& s, const Emitter& of)
    {
        Graph& g = s.graph();
        const Grid& grid = *of.grid;
        const Value index = *s.read("particle.index");
        Value made = *s.read(of.name + ".position");
        for (u32 axis = 0; axis < 3; ++axis)
            if (grid.shift[axis])
                made.parts[axis] = g.add(made.parts[axis],
                    g.add(g.multiply(index.parts[axis], g.number(grid.size[axis])), g.number(grid.middle[axis] + 0.5f * (grid.size[axis] - grid.extent[axis]))));
            else
                made.parts[axis] = g.add(made.parts[axis], g.number(grid.middle[axis]));
        return made;
    }

    // A place of an emitter's space in cells from the corner of a grid.
    static std::array<Node, 3> in_cells(Script& s, const Emitter& from, const Emitter& to, std::array<Node, 3> place)
    {
        Graph& g = s.graph();
        const Grid& grid = *to.grid;
        const auto position = s.read("engine.position"), rotation = s.read("engine.rotation"), scale = s.read("engine.scale");
        const auto turned = [&](const std::array<Node, 3>& v, const bool back) {
            std::array<Node, 3> q;
            for (u32 i = 0; i < 3; ++i)
                q[i] = back ? g.minus(rotation->parts[i]) : rotation->parts[i];
            const auto cross = [&](const std::array<Node, 3>& a, const std::array<Node, 3>& b) {
                const auto part = [&](const u32 i, const u32 k) { return g.subtract(g.multiply(a[i], b[k]), g.multiply(a[k], b[i])); };
                return std::array<Node, 3>{part(1, 2), part(2, 0), part(0, 1)};
            };
            std::array<Node, 3> half = cross(q, v);
            for (u32 i = 0; i < 3; ++i)
                half[i] = g.add(half[i], g.multiply(rotation->parts[3], v[i]));
            half = cross(q, half);
            for (u32 i = 0; i < 3; ++i)
                half[i] = g.add(v[i], g.multiply(g.number(2), half[i]));
            return half;
        };
        if (!from.local)
            for (u32 i = 0; i < 3; ++i)
                place[i] = g.subtract(place[i], position->parts[i]);
        if (from.local && !to.local)
        {
            for (u32 i = 0; i < 3; ++i)
                place[i] = g.multiply(place[i], scale->parts[i]);
            place = turned(place, false);
        }
        else if (!from.local && to.local)
        {
            place = turned(place, true);
            for (u32 i = 0; i < 3; ++i)
                place[i] = g.divide(place[i], scale->parts[i]);
        }
        for (u32 i = 0; i < 3; ++i)
            place[i] = grid.shift[i] ? g.add(g.multiply(place[i], g.number(1 / grid.size[i])), g.number(0.5f * float(grid.cells[i]) - grid.middle[i] / grid.size[i])) : g.number(0);
        return place;
    }

    // Beside a number of the cells: what others pour, until a pass takes it.
    static const Store::Entry* poured_of(EmitterDraft& e, const std::string_view name)
    {
        const Store::Entry* const known = kept_there(e, std::format("particle.{}", name));
        if (!known || known->type.kind != Kind::Float)
            return nullptr;
        const std::string poured = std::format("particle.poured.{}", name);
        e.particle.declare(poured, Type(known->type));
        return e.particle.find(poured);
    }

    // What an emitter or a grid asks of cells, or pours into them. Answers what is wrong.
    std::optional<std::string> ask_cells(EmitterDraft& e, Script& s, std::vector<Written::Asked>& asked, const Script::CellsAsk& ask, Value& answer)
    {
        using How = Script::CellsAsk::How;
        Graph& g = s.graph();
        EmitterDraft* const of = ask.grid.empty() ? &e : const_cast<EmitterDraft*>(emitter_named(ask.grid));
        if (!of || !of->made.grid)
            return ask.grid.empty() ? std::format("'{}' has no cells: the name of a grid goes before a point", e.made.name) : std::format("there is no grid '{}'", ask.grid);
        if (ask.how == How::Beside && of != &e)
            return "only cells of the same grid lie beside one another";
        if (of->made.target != e.made.target)
            return std::format("'{}' and '{}' run at different places, one cannot ask the other", of->made.name, e.made.name);
        const bool pours = ask.how == How::Pour, is_poured = pours || begins(ask.name, "poured.");
        const std::string_view own = is_poured && !pours ? after_point(ask.name) : std::string_view(ask.name);
        const std::string name = std::format("particle.{}{}", is_poured ? "poured." : "", own);
        const Store::Entry* const known = is_poured ? poured_of(*of, own) : kept_there(*of, name);
        if (!known)
            return std::format("'{}' is not something that begins in cell.spawn of '{}'{}", own, of->made.name, is_poured ? " and can be divided" : "");
        const Store::Entry entry = *known;
        if ((pours || ask.how == How::Sample) && (entry.type.kind != Kind::Float || (is_poured && !pours)))
            return std::format("'{}' is not something there is between cells", ask.name);
        const auto edge = ask.edge.empty() ? std::optional(of->made.grid->edge) : edge_named(ask.edge);
        if (!edge)
            return "the edge of a grid is clamp, wrap or nothing";
        if (*edge == Grid::Edge::Nothing)
            of->read_past_edge.insert(name);
        answer.type = entry.type;
        if (entry.fixed && !pours)
        {
            for (u32 i = 0; i < entry.type.width; ++i)
                answer.parts[i] = constant(g, entry.type.kind, entry.bits[i]);
            return {};
        }

        const u32 number = u32(of - m_emitters.data());
        const auto answer_with = [&](const Node call) {
            if (call == no_node)
                return;
            asked.push_back({call, number, name});
            for (u32 i = 0; i < entry.type.width && !pours; ++i)
                answer.parts[i] = is_poured ? g.multiply(g.to_float(g.answer(call, i, Kind::Int)), g.number(1 / of->made.grid->precision))
                                            : g.answer(call, i, entry.type.kind);
        };
        // Those next to the cells of a page are read all at once.
        std::vector<Node> arguments{ask.asked, g.whole(s32(number)), g.whole(s32(entry.slot)), g.whole(entry.type.width), g.whole(s32(*edge))};
        if (ask.how == How::Beside && std::ranges::all_of(ask.place, [&](const Node away) { return g.is_constant(away); }))
        {
            arguments.push_back(s.read("particle.id")->parts[0]);
            arguments.insert(arguments.end(), ask.place.begin(), ask.place.end());
            answer_with(g.call(world_beside, arguments, false));
            return {};
        }
        std::array<Node, 3> place = ask.place;
        if (pours || ask.how == How::Sample)
            place = in_cells(s, e.made, of->made, place);
        else if (ask.how == How::Beside)
            for (u32 i = 0; i < 3; ++i)
                place[i] = g.int_add(g.to_int(s.read("particle.index")->parts[i]), place[i]);
        arguments.insert(arguments.end(), place.begin(), place.end());
        if (ask.amount)
        {
            const Value amount = s.need(*ask.amount, entry.type, ask.at, pours ? "pour" : "held");
            arguments.insert(arguments.end(), amount.parts.begin(), amount.parts.begin() + entry.type.width);
        }
        answer_with(g.call(pours ? world_pour : ask.how == How::Sample ? world_sample : world_cells, arguments, pours));
        return {};
    }

    Script::Surroundings around_particles(EmitterDraft& e, Graph& g, const bool birth, Layout* born, const HandlerDraft* handler)
    {
        Script::Surroundings around;
        around.spaces = m_spaces;
        around.full = [&e, birth](const std::string_view name) {
            return begins(name, "emitter.") ? std::format("{}.{}", e.made.name, after_point(name))
                // What has been poured is known to the passes; a cell begins with nothing of it.
                : begins(name, "cell.poured.") && !birth ? std::string(after_point(name))
                : begins(name, "cell.")     ? std::format("particle.{}", after_point(name))
                : begins(name, "agent.")    ? std::format("particle.{}", after_point(name))
                : begins(name, "signal.")   ? std::format("particle.signal_{}", after_point(name))
                                            : std::string(name);
        };
        const auto of_birth = [&e, &g, born](const std::string& name, const Type type) {
            Value made;
            made.type = type;
            const u32 slot = e.particle.slots() + born_slot(*born, name, type);
            for (u32 i = 0; i < type.width; ++i)
                made.parts[i] = g.attribute(slot + i, type.kind);
            return made;
        };
        const std::function<Value()> moment = birth && e.interpolated
            ? std::function<Value()>([of_birth] { return of_birth("spawn.fraction", types::number); })
            : std::function<Value()>();
        around.first = [this, &e, &g, birth, handler, of_birth, moment](const std::string& name) -> std::optional<Value> {
            if (begins(name, "particle."))
            {
                if (name == "particle.normalized_age")
                    return {};
                const Standard* const standard = find_standard(name);
                if (birth)
                {
                    if (name == "particle.id")
                        return of_birth("spawn.id", types::whole);
                    if (e.made.grid && name == "particle.in_level")
                        return of_birth("spawn.in_level", types::number);
                    if (name == "particle.position")
                        return place_of(g, e.made.name + ".position", [&](const std::string& of) { return instance_for_particles(g, of, moment); });
                    return standard ? std::optional(value_of(g, *standard)) : std::nullopt;
                }
                const Store::Entry* const entry = kept_there(e, name);
                if (!entry)
                    return {};
                return kept(g, *entry, [&](const u32 slot, const Kind kind) { return g.attribute(slot, kind); });
            }
            if (begins(name, "spawn."))
            {
                if (!birth)
                    return {};
                const bool is_whole = name == "spawn.id" || name == "spawn.index" || name == "spawn.count" || name == "spawn.group";
                if (!is_whole && name != "spawn.fraction" && name != "spawn.dt")
                    return {};
                return of_birth(name, {is_whole ? Kind::Int : Kind::Float, 1});
            }
            if (begins(name, "event."))
            {
                if (!birth || !handler)
                    return {};
                const auto type = field_of(*handler, after_point(name));
                return type ? std::optional(of_birth(name, *type)) : std::nullopt;
            }
            if (begins(name, "transient."))
            {
                const Standard* const standard = find_standard(name);
                return standard ? std::optional(value_of(g, *standard)) : std::nullopt;
            }
            if (begins(name, "record."))
                return {};
            if (begins(name, "poured."))
            {
                const Store::Entry* const entry = e.made.grid ? poured_of(e, after_point(name)) : nullptr;
                if (!entry)
                    return {};
                Value made;
                made.type = entry->type;
                for (u32 i = 0; i < entry->type.width; ++i)
                    made.parts[i] = g.multiply(g.to_float(g.attribute(entry->slot + i, Kind::Int)), g.number(1 / e.made.grid->precision));
                return made;
            }
            return instance_for_particles(g, name, moment);
        };
        around.begins = keeping(g, e.beginnings, e.particle);
        around.may_write = [is_grid = e.made.grid.has_value()](const std::string_view name) {
            return (begins(name, "particle.") && name != "particle.id" && name != "particle.normalized_age" && !is_told(name) &&
                       !(is_grid && (name == "particle.index" || name == "particle.position" || name == "particle.in_level"))) ||
                begins(name, "transient.") || begins(name, "record.");
        };
        around.event = [this, &e](const Script::Emission& emission) {
            if (e.made.grid)
                problem(m_text.place, std::format("the cells of '{}' tell of nothing: '{}'", e.made.name, emission.event));
            return is_heard(e, emission.event) ? event_number(e, emission) : Script::nobody_hears;
        };
        around.child = [this](const std::string_view name, const bool is_sound, std::vector<std::string> gives) {
            const auto number_in = [](auto& all, auto one) {
                const auto known = std::ranges::find(all, one);
                const u32 number = u32(known - all.begin());
                if (known == all.end())
                    all.push_back(std::move(one));
                return number;
            };
            return is_sound ? number_in(m_made->sounds, std::string(name)) | Played::sound :
                              number_in(m_made->children, Effect::Child{std::string(name), std::move(gives)});
        };
        return around;
    }

    // The type of what an event tells.
    std::optional<Type> field_of(const HandlerDraft& handler, const std::string_view field) const
    {
        if (handler.made.emitter == no_slot)
        {
            const Block* const channel = m_library.channel(handler.made.event);
            const Property* const property = channel ? channel->find(field) : nullptr;
            if (!property)
                return {};
            const bool whole = property->value->kind == Expression::Kind::Call && property->value->text == "int";
            const u8 width = property->value->kind == Expression::Kind::Vector ? u8(property->value->arguments.size()) : u8(1);
            return Type{whole ? Kind::Int : Kind::Float, width};
        }
        for (const Event& event : m_emitters[handler.made.emitter].made.events)
            if (event.name == handler.made.event)
                if (const Layout::Entry* const entry = event.record.find(field))
                    return entry->type;
        return {};
    }

    bool is_heard(const EmitterDraft& e, const std::string_view event) const
    {
        const u32 number = u32(&e - m_emitters.data());
        return m_library.channel(event) || std::ranges::any_of(m_emitters, [&](const EmitterDraft& other) {
            return std::ranges::any_of(other.handlers, [&](const HandlerDraft& handler) { return handler.made.emitter == number && handler.made.event == event; });
        });
    }

    u32 event_number(EmitterDraft& e, const Script::Emission& emission)
    {
        auto& events = e.made.events;
        auto event = std::ranges::find(events, emission.event, &Event::name);
        const bool known = event != events.end();
        if (!known)
        {
            events.push_back({emission.event, {}, m_library.channel(emission.event) != nullptr});
            event = events.end() - 1;
        }
        bool same = !known || event->record.entries.size() == emission.fields.size();
        for (const auto& [name, value] : emission.fields)
        {
            if (known)
            {
                const Layout::Entry* const entry = event->record.find(name);
                same &= entry && entry->type == value.type;
            }
            else
                event->record.add(name, value.type);
        }
        if (!same)
            problem(m_text.place, std::format("the event '{}' of '{}' is told in two ways", emission.event, e.made.name));
        return u32(event - events.begin());
    }

    void set_seeds(Script& s, EmitterDraft& e, const bool birth)
    {
        const s32 of_emitter = s32((u32(&e - m_emitters.data()) + 1) * 0x7f4a7c15u);
        const auto steady = [&s, of_emitter] {
            Graph& g = s.graph();
            const Node base = g.int_add(s.read("engine.seed")->parts[0], g.whole(of_emitter));
            return g.scatter(g.int_add(g.int_multiply(s.read("particle.id")->parts[0], g.whole(s32(0x9e3779b1u))), base));
        };
        s.around().steady_seed = steady;
        if (birth)
            s.around().seed = [&s, steady] { return s.graph().scatter(s.graph().int_add(steady(), s.graph().whole(0x51ed270b))); };
        else
            s.around().seed = [&s, steady] {
                Graph& g = s.graph();
                return g.scatter(g.int_add(steady(), g.int_multiply(s.read("engine.tick")->parts[0], g.whole(s32(0x85ebca6bu)))));
            };
    }

    Written begin(EmitterDraft& e, const bool birth, Layout* born, const HandlerDraft* handler, const std::string& stage)
    {
        Written made;
        made.graph = std::make_unique<Graph>(e.made.target);
        auto around = around_particles(e, *made.graph, birth, born, handler);
        around.stage = stage;
        made.script = std::make_unique<Script>(*made.graph, m_library, m_problems, std::move(around), m_file);
        made.asked = std::make_unique<std::vector<Written::Asked>>();
        made.script->around().cells = [this, &e, s = made.script.get(), asked = made.asked.get()](const Script::CellsAsk& ask, Value& answer) {
            return ask_cells(e, *s, *asked, ask, answer);
        };
        // How much of its life is behind a particle is never kept: it follows from what is.
        Script* const s = made.script.get();
        s->around().first = [s, &e, birth, first = s->around().first](const std::string& name) -> std::optional<Value> {
            if (e.made.grid && name == "particle.index")
                return index_of_cell(*s, *e.made.grid);
            if (e.made.grid && name == "particle.position")
                return place_of_cell(*s, e.made);
            // In the rest of the tick after its birth: write_spawn gives it once it is known that somebody reads it.
            if (birth && (begins(name, "particle.initial.") || begins(name, "particle.previous.")))
            {
                const auto now = s->read("particle." + name.substr(begins(name, "particle.initial.") ? 17 : 18));
                if (now)
                    e.particle.declare(name, now->type);
                return now;
            }
            // Who goes on with every fourth frame lives through four of them at once.
            if (name == "engine.dt" && !birth && e.made.levels.count > 1 && s->around().stage != "show")
                return s->read(s->around().stage == "stage" ? "particle.step" : "particle.behind");
            if (name != "particle.normalized_age")
                return first(name);
            Graph& g = s->graph();
            const auto age = s->read("particle.age"), lifetime = s->read("particle.lifetime");
            return s->of(g.smaller(g.divide(age->parts[0], lifetime->parts[0]), g.number(1)), Kind::Float);
        };
        set_seeds(*s, e, birth);
        return made;
    }

    static std::vector<std::string> names_with(const Store& store, const std::string_view beginning)
    {
        std::vector<std::string> names;
        for (const Store::Entry& entry : const_cast<Store&>(store).entries())
            if (begins(entry.name, beginning))
                names.push_back(entry.name);
        return names;
    }

    void tell_of(EmitterDraft& e, Script& s, const std::string_view event, const Node whom)
    {
        const auto wanted = e.told.find(event);
        if (wanted == e.told.end())
            return;
        std::vector<NamedValue> fields;
        for (const std::string& field : wanted->second)
            if (auto value = s.read("particle." + field))
                fields.emplace_back(field, *value);
        s.tell(std::string(event), whom, std::move(fields));
    }

    void run_stage(const EmitterDraft& e, Script& s, const std::string_view kind)
    {
        s.around().stage = kind;
        if (e.made.grid && kind == "particle.spawn")
            s.around().stage = "cell.spawn";
        for (const Block* const block : e.stages)
            if (block->kind == kind || (begins(kind, "particle.") && is_of_particles(block->kind, after_point(kind))))
                s.run(block->statements);
    }

    // What a particle has been called since its last tick it answers before anything else.
    void answer_signals(const EmitterDraft& e, Script& s)
    {
        if (e.signals.empty())
            return;
        Graph& g = s.graph();
        s.around().stage = "particle.update";
        const Node called = s.read("particle.signals")->parts[0];
        for (u32 i = 0; i < e.signals.size(); ++i)
            s.run_for(g.int_less(g.shift_left(called, 31 - i), g.whole(0)), e.signals[i]->statements, e.signals[i]->place);
        s.write("particle.signals", s.whole(0));
    }

    void write_update(EmitterDraft& e, Script& s)
    {
        Graph& g = s.graph();
        for (const std::string& name : names_with(e.particle, "particle.previous."))
            if (auto value = s.read("particle." + name.substr(18)))
                s.write(name, *value);
        if (e.ages)
        {
            const Node age = g.add(s.read("particle.age")->parts[0], s.read("engine.dt")->parts[0]);
            s.write("particle.age", s.of(age, Kind::Float));
            s.kill(g.less_equal(s.read("particle.lifetime")->parts[0], age));
        }
        answer_signals(e, s);
        run_stage(e, s, "particle.update");
        if (e.moves && !s.has_called("solve"))
            s.run_module("solve");
        tell_of(e, s, "death", g.opposite(s.alive()));
        if (e.made.levels.count > 1)
        {
            s.write("particle.step", *s.read("engine.dt"));
            s.write("particle.behind", s.number(0));
        }
    }

    void write_spawn(EmitterDraft& e, Written& written, const HandlerDraft* handler)
    {
        Script& s = *written.script;
        s.read("particle.id");
        run_stage(e, s, "particle.spawn");
        if (handler)
            s.run(handler->text->statements);
        begin_with(s, e.beginnings);
        for (const std::string& name : names_with(e.particle, "particle.initial."))
            if (auto value = s.read("particle." + name.substr(17)))
                s.write(name, *value);
        for (const std::string& name : names_with(e.particle, "particle.poured."))
        {
            Value nothing;
            nothing.type = e.particle.find(name)->type;
            std::fill_n(nothing.parts.begin(), nothing.type.width, s.graph().number(0));
            s.write(name, nothing);
        }
        tell_of(e, s, "birth", s.graph().truth(true));
        if (!e.interpolated)
            return;
        // What is left of the tick after the birth.
        s.write("engine.dt", *s.read("spawn.dt"));
        set_seeds(s, e, false);
        write_update(e, s);
    }

    void write_renderer(EmitterDraft& e, RendererDraft& renderer)
    {
        renderer.show = begin(e, false, nullptr, nullptr, "show");
        Script& s = *renderer.show.script;
        const auto record = record_of(renderer.made.shown);
        s.around().written = [&e](const std::string_view name) {
            const auto writes = [&](const Written& one) { return one.script->has_written(name); };
            return writes(e.spawn) || writes(e.update) || std::ranges::any_of(e.passes, writes, &PassDraft::written) ||
                std::ranges::any_of(e.handlers, writes, &HandlerDraft::spawn);
        };
        s.around().first = [&s, &e, record, first = s.around().first](const std::string& name) -> std::optional<Value> {
            // Between two ticks it goes on the way it went.
            if (name == "particle.position" && e.made.levels.count > 1)
            {
                Graph& g = s.graph();
                auto place = first(name);
                const auto velocity = s.read("particle.velocity");
                const Node behind = s.read("particle.behind")->parts[0];
                for (u32 i = 0; i < 3; ++i)
                    place->parts[i] = g.add(place->parts[i], g.multiply(velocity->parts[i], behind));
                return place;
            }
            if (!begins(name, "record."))
                return first(name);
            const auto found = std::ranges::find(record, name, &Standard::name);
            return found == record.end() ? std::nullopt : std::optional(value_of(s.graph(), *found));
        };
        // Which module makes the records: `by = my_sprites` in place of the library's.
        std::string module_name = "show_" + renderer.text->kind;
        if (const Property* const by = renderer.text->find("by"))
            if (const auto given = setting(*by->value); given && !given->width)
                module_name = given->text;
        const Module* const module = m_library.module(module_name);
        if (!module)
        {
            problem(renderer.text->place, std::format("the module '{}' is missing", module_name));
            return;
        }
        std::vector<Script::Given> given;
        renderer.made.settings = {};
        for (const Property& property : renderer.text->properties)
            if (std::ranges::find(module->inputs, property.name, &Input::name) != module->inputs.end())
                given.push_back({property.name, property.value.get()});
            else if (const auto value = setting(*property.value))
            {
                const auto known = std::ranges::find(renderer_settings, property.name, &RendererSetting::name);
                if (known == std::end(renderer_settings) || (!known->of.empty() && !known->of.contains(renderer.text->kind)))
                    problem(property.place, std::format("a {} has no '{}'", renderer.text->kind, property.name));
                keep(renderer.made.settings, property, *value);
            }
        s.run_module(module_name, given);
    }

    // ------------------------------------------------------------------------------------------- Stages of instances

    Written begin_instance(const bool start)
    {
        Written made;
        made.graph = std::make_unique<Graph>(Target::Processor);
        Graph& g = *made.graph;
        Script::Surroundings around;
        around.spaces = m_spaces;
        around.first = [this, &g, start](const std::string& name) -> std::optional<Value> {
            const auto read = [&](const std::string& of) -> std::optional<Value> {
                const bool outside = is_outside(of);
                const auto entry = instance_entry(of);
                if (!entry)
                    return {};
                if (start && !outside)
                {
                    const Standard* const standard = standard_of_instance(of);
                    return standard ? std::optional(value_of(g, *standard)) : std::nullopt;
                }
                return kept(g, *entry, [&](const u32 slot, const Kind kind) { return g.attribute(slot, kind); });
            };
            if (auto place = place_of(g, name, read))
                return place;
            return read(name);
        };
        around.begins = keeping(g, m_beginnings, m_instance);
        around.may_write = [](const std::string_view name) {
            return !begins(name, "engine.") && !begins(name, "user.") && !begins(name, "particle.") && !is_outside(name);
        };
        made.script = std::make_unique<Script>(g, m_library, m_problems, std::move(around), m_file);
        return made;
    }

    void enter(Script& s, const EmitterDraft* const e)
    {
        const std::string name = e ? e->made.name : "system";
        s.around().full = [name](const std::string_view given) {
            return begins(given, "emitter.") ? std::format("{}.{}", name, after_point(given)) : std::string(given);
        };
        const s32 whose = s32((e ? u32(e - m_emitters.data()) + 1 : 0) * 0x6c078965u);
        s.around().steady_seed = [&s, whose] {
            Graph& g = s.graph();
            return g.scatter(g.int_add(s.read("engine.seed")->parts[0], g.whole(whose)));
        };
        s.around().seed = [&s, steady = s.around().steady_seed] {
            Graph& g = s.graph();
            return g.scatter(g.int_add(steady(), g.int_multiply(s.read("engine.tick")->parts[0], g.whole(s32(0x85ebca6bu)))));
        };
    }

    void write_instance()
    {
        m_start = begin_instance(true);
        m_update = begin_instance(false);
        const auto system = [&](Script& s, const std::string_view kind) {
            enter(s, nullptr);
            s.around().stage = kind;
            for (const Block& block : m_text.blocks)
                if (block.kind == kind)
                    s.run(block.statements);
        };
        system(*m_start.script, "system.spawn");
        for (EmitterDraft& e : m_emitters)
        {
            enter(*m_start.script, &e);
            run_stage(e, *m_start.script, "emitter.spawn");
        }
        begin_with(*m_start.script, m_beginnings);
        declare_all(*m_start.script);

        Script& s = *m_update.script;
        const auto grow = [&s](const std::string& name) {
            Graph& g = s.graph();
            s.write(name, s.of(g.add(s.read(name)->parts[0], s.read("engine.dt")->parts[0]), Kind::Float));
        };
        grow("system.age");
        grow("system.loop_age");
        system(s, "system.update");
        for (EmitterDraft& e : m_emitters)
        {
            enter(s, &e);
            grow(e.made.name + ".age");
            grow(e.made.name + ".loop_age");
            e.spawners = 0;
            s.around().spawn = [&s, &e](const Value& count, const Value& first, const Value& every, const Value& group) {
                const std::string name = std::format("{}.spawner{}", e.made.name, e.spawners++);
                Graph& g = s.graph();
                // Nothing is born of one that has ended or of an effect that is about to.
                const Node goes_on = g.int_equal(g.int_add(s.read(e.made.name + ".state")->parts[0], s.read("system.state")->parts[0]), g.whole(0));
                const Node ended = g.either(g.opposite(goes_on), s.read("engine.stopping")->parts[0]);
                s.write(name + ".count", s.of(g.choose(ended, g.whole(0), count.parts[0]), Kind::Int));
                s.write(name + ".first", first);
                s.write(name + ".every", every);
                s.write(name + ".group", group);
            };
            run_stage(e, s, "emitter.update");
            s.around().spawn = nullptr;
        }
        declare_all(s);
    }

    // What the particles may read from then on.
    void declare_all(const Script& s)
    {
        for (const auto& [name, value] : s.all())
            if (!value.is_symbol() && !value.is_record())
                m_instance.declare(name, value.type);
    }

    // ------------------------------------------------------------------------------------------------------- Rounds

    void write_all()
    {
        m_instance.begin_round();
        m_made->children.clear();
        m_made->sounds.clear();
        for (EmitterDraft& e : m_emitters)
        {
            e.particle.begin_round();
            e.read_by_others.clear();
            e.read_past_edge.clear();
        }
        write_instance();
        const auto write_births = [this](EmitterDraft& e) {
            e.made.born = {};
            e.spawn = begin(e, true, &e.made.born, nullptr, "particle.spawn");
            write_spawn(e, e.spawn, nullptr);
            for (const auto& [name, value] : e.spawn.script->all())
                if (begins(name, "particle.") && name != "particle.normalized_age" && !(e.made.grid && (name == "particle.index" || name == "particle.position")))
                    e.particle.declare(name, value.type);
        };
        // What the cells keep is known before anybody asks for it.
        for (EmitterDraft& e : m_emitters)
            e.spawn = {};
        for (EmitterDraft& e : m_emitters)
            if (e.made.grid)
                write_births(e);
        for (EmitterDraft& e : m_emitters)
        {
            if (!e.made.grid)
                write_births(e);
            if (is_named(e))
                e.particle.declare("particle.id", types::whole);
            e.update = begin(e, false, nullptr, nullptr, "particle.update");
            write_update(e, *e.update.script);
        }
        for (EmitterDraft& e : m_emitters)
        {
            for (size_t i = 0; i < e.passes.size(); ++i)
            {
                PassDraft& pass = e.passes[i];
                const Stage& stage = e.made.stages[i];
                pass.written = begin(e, false, nullptr, nullptr, e.made.grid ? "cell.update" : "stage");
                if (stage.meets == Stage::Meets::Nobody)
                    pass.written.script->run(pass.text->statements);
                else
                    write_meeting(e, stage, pass);
                if (e.made.grid && or_none(*pass.written.graph, pass.written.script->alive()) != no_node)
                    problem(pass.text->place, "the cells of a grid are not killed");
            }
            // The last pass that looks at what has been poured empties it.
            for (const std::string& name : names_with(e.particle, "particle.poured."))
                for (auto pass = e.passes.rbegin(); pass != e.passes.rend(); ++pass)
                    if (Script& s = *pass->written.script; s.all().contains(after_point(name)))
                    {
                        Value nothing;
                        nothing.type = e.particle.find(name)->type;
                        std::fill_n(nothing.parts.begin(), nothing.type.width, s.graph().number(0));
                        s.write(name, nothing);
                        break;
                    }
        }
        for (EmitterDraft& e : m_emitters)
            for (HandlerDraft& handler : e.handlers)
            {
                handler.made.born = {};
                handler.spawn = begin(e, true, &handler.made.born, &handler, "particle.spawn");
                write_spawn(e, handler.spawn, &handler);
            }
        for (EmitterDraft& e : m_emitters)
            for (RendererDraft& renderer : e.renderers)
                write_renderer(e, renderer);
    }

    static std::string of_others(const EmitterDraft& e, const Stage& stage) { return std::format("{}.{}.other.", e.made.name, stage.name); }

    // The stage as one particle sees one other. Who is near is told to it as a number of the instance: eight that are side by
    // side meet the same one at a time. Who is linked is another one for each, and is told as the numbers of a birth are.
    void write_meeting(EmitterDraft& e, const Stage& stage, PassDraft& pass)
    {
        const Block& text = *pass.text;
        Script& s = *pass.written.script;
        Graph& g = s.graph();
        const bool linked = stage.meets == Stage::Meets::Linked;
        EmitterDraft& other = m_emitters[stage.of];
        pass.met = {};
        const auto behind = [&e, &g, &pass](const std::string& name, const Type type) {
            const u32 slot = e.particle.slots() + pass.met.add(name, type).slot;
            Value made;
            made.type = type;
            for (u32 i = 0; i < type.width; ++i)
                made.parts[i] = g.attribute(slot + i, type.kind);
            return made;
        };
        s.around().first = [this, &e, &g, &s, &stage, &other, linked, behind, first = s.around().first](const std::string& name) -> std::optional<Value> {
            if (!begins(name, "other."))
                return first(name);
            const std::string its = "particle." + std::string(after_point(name));
            if (its == "particle.normalized_age")
                return s.of(g.smaller(g.divide(s.read("other.age")->parts[0], s.read("other.lifetime")->parts[0]), g.number(1)), Kind::Float);
            const Store::Entry* const known = kept_there(other, its);
            if (!known)
                return {};
            const Store::Entry there = *known;
            if (there.fixed)
                return kept(g, there, [&](const u32 slot, const Kind kind) { return g.input(slot, kind); });
            if (linked)
                return behind(name, there.type);
            const Store::Entry told = m_instance.declare(of_others(e, stage) + std::string(after_point(name)), there.type);
            return kept(g, told, [&](const u32 slot, const Kind kind) { return g.told(slot, kind); });
        };
        Node met = linked ? behind("met", {Kind::Truth, 1}).parts[0] : g.truth(true);
        for (const std::string& link : pass.links)
        {
            const auto number = s.read(link);
            if (!number || number->type != types::whole)
                problem(text.place, std::format("'{}' is not a whole number the particle has from its birth", link));
        }
        if (!linked && &other == &e)
            met = g.opposite(g.int_equal(s.read("particle.id")->parts[0], s.read("other.id")->parts[0]));
        if (stage.within > 0)
        {
            const Value way = s.binary("-", *s.read("other.position"), *s.read("particle.position"), text.place);
            Node far = g.number(0);
            for (u32 i = 0; i < 3; ++i)
                far = g.add(far, g.multiply(way.parts[i], way.parts[i]));
            met = g.both(met, g.less(far, g.number(stage.within * stage.within)));
        }
        s.run_for(met, text.statements, text.place);
        if (or_none(g, s.alive()) != no_node)
            problem(text.place, "a stage that meets others kills nothing; the next stage does");
    }

    template <typename Visit>
    static void each_later(const EmitterDraft& e, Visit&& visit)
    {
        visit(e.update);
        for (const PassDraft& pass : e.passes)
            visit(pass.written);
    }
    template <typename Visit>
    static void each_birth(const EmitterDraft& e, Visit&& visit)
    {
        visit(e.spawn);
        for (const HandlerDraft& handler : e.handlers)
            visit(handler.spawn);
    }

    static Value final_value(const Written& stage, const Store::Entry& entry)
    {
        auto value = stage.script->read(entry.name);
        if (value && value->type == entry.type)
            return *value;
        Value none;
        none.type = entry.type;
        for (u32 i = 0; i < entry.type.width; ++i)
            none.parts[i] = constant(*stage.graph, entry.type.kind, 0);
        return none;
    }

    std::vector<Node> record_nodes(const RendererDraft& renderer) const
    {
        std::vector<Node> nodes{renderer.show.script->alive()};
        for (const Standard& field : record_of(renderer.made.shown))
            add_parts(nodes, *renderer.show.script->read(std::string(field.name)));
        return nodes;
    }

    // Whether the game may ask for one of its particles by its number.
    static bool is_named(const EmitterDraft& e) { return e.made.levels.count > 1 || !e.signals.empty() || !e.asked.empty(); }

    void find_needed(EmitterDraft& e)
    {
        std::vector<Store::Entry*> waiting;
        const auto attribute = [&](const u32 slot) {
            Store::Entry* const entry = e.particle.at_slot(slot);
            if (entry && !entry->now_needed)
            {
                entry->now_needed = true;
                waiting.push_back(entry);
            }
        };
        const auto input = [&](const u32 slot) {
            Store::Entry* const entry = m_instance.at_slot(slot);
            if (!entry)
                return;
            entry->now_needed = true;
            // What is told of others has to be kept.
            for (const Stage& stage : e.made.stages)
                if (const std::string others = of_others(e, stage); begins(entry->name, others))
                    m_emitters[stage.of].read_by_others.insert("particle." + entry->name.substr(others.size()));
        };
        const auto look = [&](const Written& stage, const std::vector<Node>& roots) {
            const auto pass = std::ranges::find_if(e.passes, [&](const PassDraft& one) { return &one.written == &stage; });
            leaves(*stage.graph, roots, [&](const u32 slot) {
                attribute(slot);
                if (pass != e.passes.end() && slot < Store::behind)
                    for (const Layout::Entry& entry : pass->met.entries)
                        if (slot >= e.particle.slots() + entry.slot && slot < e.particle.slots() + entry.slot + entry.type.width && entry.name != "met")
                            m_emitters[e.made.stages[pass - e.passes.begin()].of].read_by_others.insert("particle." + std::string(after_point(entry.name)));
            }, input, [&](const Node call) {
                for (const Written::Asked& asked : *stage.asked)
                    if (asked.call == call)
                        m_emitters[asked.grid].read_by_others.insert(asked.name);
            });
        };
        each_later(e, [&](const Written& stage) {
            std::vector<Node> roots{stage.script->alive()};
            add_deeds(roots, *stage.graph);
            look(stage, roots);
        });
        for (const RendererDraft& renderer : e.renderers)
            look(renderer.show, record_nodes(renderer));
        if (is_named(e))
            attribute(e.particle.find("particle.id")->slot);
        // By their numbers they are found.
        for (size_t i = 0; i < e.passes.size(); ++i)
        {
            for (const std::string& link : e.passes[i].links)
                attribute(e.particle.find(link)->slot);
            if (!e.passes[i].links.empty())
                m_emitters[e.made.stages[i].of].read_by_others.insert("particle.id");
        }
        for (const std::string& name : e.read_by_others)
            if (const Store::Entry* const entry = kept_there(e, name))
                attribute(entry->slot);
        for (const auto& [name, place] : e.asked)
            if (const Store::Entry* const entry = e.particle.find("particle." + name))
                attribute(entry->slot);
            else if (!e.spawn.script->read("particle." + name))
                problem(place, std::format("'agent.{}' has no value at the birth", name));
        while (!waiting.empty())
        {
            const Store::Entry entry = *waiting.back();
            waiting.pop_back();
            each_later(e, [&](const Written& stage) {
                if (!stage.script->all().contains(entry.name))
                    return;
                std::vector<Node> roots;
                add_parts(roots, final_value(stage, entry));
                look(stage, roots);
            });
        }
        each_birth(e, [&](const Written& stage) {
            std::vector<Node> roots{stage.script->alive()};
            add_deeds(roots, *stage.graph);
            for (const Store::Entry& entry : e.particle.entries())
                if (entry.now_needed)
                    add_parts(roots, final_value(stage, entry));
            leaves(*stage.graph, roots, [](u32) {}, input, [&](const Node call) {
                for (const Written::Asked& asked : *stage.asked)
                    if (asked.call == call)
                        m_emitters[asked.grid].read_by_others.insert(asked.name);
            });
        });
    }

    void find_fixed(EmitterDraft& e)
    {
        for (Store::Entry& entry : e.particle.entries())
        {
            std::optional<std::array<u32, 4>> bits;
            bool same = true;
            each_birth(e, [&](const Written& stage) {
                const auto found = bits_of(*stage.graph, final_value(stage, entry));
                same &= found && (!bits || *bits == *found);
                bits = found;
            });
            each_later(e, [&](const Written& stage) {
                if (same && stage.script->all().contains(entry.name))
                    same = is_unchanged(*stage.graph, final_value(stage, entry), entry, *bits);
            });
            // Past the last cell there may be nothing, whatever all the cells have.
            const bool ends = e.read_past_edge.contains(entry.name) && bits && std::ranges::any_of(*bits, [](const u32 one) { return one != 0; });
            entry.now_fixed = same && bits && !ends && !is_told(entry.name) && !begins(entry.name, "particle.poured.") && !e.asked.contains(std::string(after_point(entry.name)));
            if (entry.now_fixed)
                entry.bits = *bits;
        }
    }

    static bool is_unchanged(const Graph& g, const Value& value, const Store::Entry& entry, const std::array<u32, 4>& bits)
    {
        for (u32 i = 0; i < entry.type.width; ++i)
        {
            const Code& code = g[value.parts[i]];
            const bool kept_on = code.op == Op::Attribute && code.a == entry.slot + i;
            if (!kept_on && !(code.op == Op::Constant && code.a == bits[i]))
                return false;
        }
        return true;
    }

    static bool is_outside(const std::string_view name)
    {
        return begins(name, "engine.") || begins(name, "user.") || begins(name, "before.") || name.contains(".other.") || name == "stage.turn" ||
            (name.ends_with(".count") && !name.contains(".spawner")) || name.ends_with(".spawn_scale");
    }

    void find_kept_by_instances()
    {
        // What the programs of the particles read has been found; what the world reads itself comes to it.
        const auto need = [&](const std::string& name) {
            if (Store::Entry* const entry = m_instance.find(name))
                entry->now_needed = true;
        };
        need("system.state");
        if (m_made->warm != no_slot)
        {
            const std::string& name = m_made->users[m_made->warm].name;
            instance_entry(name);
            need(name);
        }
        for (const EmitterDraft& e : m_emitters)
        {
            need(e.made.name + ".state");
            for (u32 i = 0; i < e.spawners; ++i)
                for (const std::string_view part : {"count", "first", "every", "group"})
                    need(std::format("{}.spawner{}.{}", e.made.name, i, part));
        }
        for (const std::string& name : names_with(m_instance, "before."))
            if (m_instance.find(name)->now_needed)
                need(name.substr(7));

        std::vector<std::string> waiting;
        for (const Store::Entry& entry : m_instance.entries())
            if (entry.now_needed)
                waiting.push_back(entry.name);
        const auto attribute = [&](const u32 slot) {
            Store::Entry* const entry = m_instance.at_slot(slot);
            if (entry && !entry->now_needed)
            {
                entry->now_needed = true;
                waiting.push_back(entry->name);
            }
        };
        while (!waiting.empty())
        {
            const std::string name = waiting.back();
            waiting.pop_back();
            if (is_outside(name))
                continue;
            const Store::Entry entry = *m_instance.find(name);
            for (const Written* const stage : {&m_start, &m_update})
                if (stage->script->all().contains(name))
                {
                    std::vector<Node> roots;
                    add_parts(roots, final_value(*stage, entry));
                    leaves(*stage->graph, roots, attribute, [](u32) {});
                }
        }

        for (Store::Entry& entry : m_instance.entries())
        {
            entry.now_fixed = false;
            if (is_outside(entry.name))
                continue;
            const bool begun = m_start.script->all().contains(entry.name) || standard_of_instance(entry.name);
            auto bits = begun ? bits_of(*m_start.graph, final_value(m_start, entry)) : std::nullopt;
            if (m_update.script->all().contains(entry.name))
            {
                const Value later = final_value(m_update, entry);
                if (!begun)
                    bits = bits_of(*m_update.graph, later);
                if (bits && !is_unchanged(*m_update.graph, later, entry, *bits))
                    bits.reset();
            }
            entry.now_fixed = bits.has_value();
            if (bits)
                entry.bits = *bits;
        }
    }

    // ----------------------------------------------------------------------------------------------- What comes of it

    // Work that comes out the same for all particles of an instance is done once for it, by its own program.
    Program hoist(Written& stage, std::vector<Output> outputs, Node alive, std::vector<Output>& of_instance)
    {
        const Graph& from = *stage.graph;
        std::vector<Node> roots{alive};
        for (const Output& output : outputs)
            roots.push_back(output.value);
        add_deeds(roots, from);

        std::vector<bool> live(from.codes().size()), taken_out(from.codes().size());
        for (const Node root : roots)
        {
            live[root] = true;
            taken_out[root] = from[root].rate == Rate::Instance;
        }
        for (Node node = Node(live.size()); node--;)
        {
            if (!live[node] || from[node].rate == Rate::Instance)
                continue;
            const Code& code = from[node];
            const auto see = [&](const Node of) {
                live[of] = true;
                taken_out[of] = taken_out[of] || from[of].rate == Rate::Instance;
            };
            const u32 operands = operands_of(code.op);
            if (operands > 0 || code.op == Op::Answer)
                see(code.a);
            if (operands > 1)
                see(code.b);
            if (operands > 2)
                see(code.c);
            if (code.op == Op::Call)
                for (const Node argument : from.arguments_of(code))
                    see(argument);
        }

        Graph made(from.target());
        std::vector<Node> known(from.codes().size(), no_node), known_by_instance(from.codes().size(), no_node);
        for (Node node = 0; node < known.size(); ++node)
        {
            const Code& code = from[node];
            if (code.op != Op::Input)
                continue;
            const Store::Entry* const entry = m_instance.at_slot(code.a);
            known_by_instance[node] = final_value(m_update, *entry).parts[code.a - entry->slot];
        }
        for (Node node = 0; node < known.size(); ++node)
        {
            const Code& code = from[node];
            if (!taken_out[node] || code.op == Op::Input)
                continue;
            Node of_theirs = node;
            Node* const wanted[]{&of_theirs};
            m_update.graph->copy(from, wanted, known_by_instance);
            // The same work of two emitters is one.
            const auto done = std::ranges::find_if(of_instance, [&](const Output& o) { return o.value == of_theirs; });
            const u32 slot = done != of_instance.end() ? done->slot : m_instance.add_slots(1);
            if (done == of_instance.end())
                of_instance.push_back({slot, of_theirs});
            known[node] = made.input(slot, code.kind);
        }
        std::vector<Node> copied = roots;
        std::vector<Node*> places;
        for (Node& node : copied)
            places.push_back(&node);
        made.copy(from, places, known);
        for (size_t i = 0; i < outputs.size(); ++i)
            outputs[i].value = copied[i + 1];
        return assemble(made, outputs, or_none(made, copied[0]));
    }

    static void add_outputs(std::vector<Output>& outputs, const Graph& g, const Store::Entry& entry, const Value& value)
    {
        for (u32 i = 0; i < entry.type.width; ++i)
        {
            const Code& code = g[value.parts[i]];
            if (code.op != Op::Attribute || code.a != entry.slot + i)
                outputs.push_back({entry.slot + i, value.parts[i]});
        }
    }

    Kept kept_of(const std::string& name)
    {
        const Store::Entry* const entry = m_instance.find(name);
        return !entry ? Kept{} : entry->fixed ? Kept{no_slot, entry->bits[0]} : Kept{entry->slot, 0};
    }

    static Node or_none(const Graph& g, const Node alive) { return g.is_constant(alive) && g.truth_of(alive) ? no_node : alive; }

    void finish(EmitterDraft& e, std::vector<Output>& of_instance)
    {
        Emitter& made = e.made;
        made.particle = e.particle.layout();
        const auto spawn = [&](const Written& stage) {
            std::vector<Output> outputs;
            for (const Store::Entry& entry : e.particle.entries())
                if (entry.slot < Store::behind)
                {
                    const Value value = final_value(stage, entry);
                    for (u32 i = 0; i < entry.type.width; ++i)
                        outputs.push_back({entry.slot + i, value.parts[i]});
                }
            return assemble(*stage.graph, outputs, or_none(*stage.graph, stage.script->alive()));
        };
        made.spawn = spawn(e.spawn);
        const auto later = [&](Written& stage) {
            std::vector<Output> outputs;
            for (const Store::Entry& entry : e.particle.entries())
                if (entry.slot < Store::behind && stage.script->all().contains(entry.name))
                    add_outputs(outputs, *stage.graph, entry, final_value(stage, entry));
            return hoist(stage, std::move(outputs), stage.script->alive(), of_instance);
        };
        made.update = later(e.update);
        for (size_t i = 0; i < e.passes.size(); ++i)
        {
            Stage& stage = made.stages[i];
            const Written& pass = e.passes[i].written;
            // What changes with every turn cannot be worked out beforehand.
            if (stage.meets == Stage::Meets::Nobody && !pass.script->all().contains("stage.turn"))
            {
                stage.program = later(e.passes[i].written);
                continue;
            }
            // What is told of the other one changes with every pair: nothing of it can be worked out beforehand.
            std::vector<Output> outputs;
            for (const Store::Entry& entry : e.particle.entries())
                if (entry.slot < Store::behind && pass.script->all().contains(entry.name))
                    add_outputs(outputs, *pass.graph, entry, final_value(pass, entry));
            stage.program = assemble(*pass.graph, outputs, or_none(*pass.graph, pass.script->alive()));
            if (stage.meets == Stage::Meets::Nobody)
                continue;
            Store& theirs = m_emitters[stage.of].particle;
            const auto told = [&](const std::string_view name, const u32 to, const Type type) {
                if (const Store::Entry* const its = theirs.find("particle." + std::string(name)); its && its->slot < Store::behind)
                    stage.others.push_back({its->slot, to, type.width});
            };
            if (stage.meets == Stage::Meets::Linked)
            {
                for (const Layout::Entry& entry : e.passes[i].met.entries)
                    if (const u32 to = e.particle.slots() + entry.slot; entry.name == "met")
                        stage.met = to;
                    else
                        told(after_point(entry.name), to, entry.type);
                for (const std::string& link : e.passes[i].links)
                {
                    const Store::Entry& entry = *e.particle.find(link);
                    stage.links.push_back(entry.fixed ? Kept{no_slot, entry.bits[0]} : Kept{entry.slot, 0});
                }
                continue;
            }
            const std::string others = of_others(e, stage);
            for (const Store::Entry& entry : m_instance.entries())
                if (begins(entry.name, others) && entry.slot < Store::behind)
                    told(std::string_view(entry.name).substr(others.size()), entry.slot, entry.type);
        }

        for (HandlerDraft& handler : e.handlers)
        {
            handler.made.spawn = spawn(handler.spawn);
            handler.made.taken.clear();
            const Layout* record = nullptr;
            if (handler.made.emitter != no_slot)
            {
                for (const Event& event : m_emitters[handler.made.emitter].made.events)
                    if (event.name == handler.made.event)
                        record = &event.record;
                if (!record)
                    problem(handler.text->place, std::format("'{}' tells of no '{}'", m_emitters[handler.made.emitter].made.name, handler.made.event));
            }
            const Layout channel = record ? Layout{} : channel_record(handler.made.event);
            if (!record)
            {
                record = &channel;
                handler.made.record = channel;
            }
            for (const Layout::Entry& entry : handler.made.born.entries)
                if (begins(entry.name, "event."))
                    if (const Layout::Entry* const source = record->find(after_point(entry.name)))
                        for (u32 i = 0; i < entry.type.width; ++i)
                            handler.made.taken.emplace_back(source->slot + i, entry.slot + i);
            made.handlers.push_back(std::move(handler.made));
        }

        for (RendererDraft& renderer : e.renderers)
        {
            std::vector<Node> nodes = record_nodes(renderer);
            std::vector<Output> outputs;
            for (u32 i = 1; i < nodes.size(); ++i)
                outputs.push_back({i - 1, nodes[i]});
            for (const Standard& field : record_of(renderer.made.shown))
                renderer.made.record.add(after_point(field.name), field.type);
            renderer.made.program = assemble(*renderer.show.graph, outputs, or_none(*renderer.show.graph, nodes[0]), true);
            made.renderers.push_back(std::move(renderer.made));
        }

        for (u32 i = 0; i < e.spawners; ++i)
        {
            const std::string name = std::format("{}.spawner{}", made.name, i);
            made.spawners.push_back({kept_of(name + ".count"), kept_of(name + ".first"), kept_of(name + ".every"), kept_of(name + ".group")});
        }
        made.state = kept_of(made.name + ".state");
        made.ends = made.state.slot != no_slot || made.state.bits;

        const auto of_particle = [&](const std::string_view name, const u32 part) -> Kept {
            const Store::Entry* const entry = e.made.grid && name == "particle.position" ? nullptr : e.particle.find(name);
            if (entry && !entry->fixed && entry->slot < Store::behind)
                return {entry->slot + part, 0};
            return {no_slot, entry && entry->fixed ? entry->bits[part] : std::bit_cast<u32>(find_standard(name)->value[part])};
        };
        for (u32 i = 0; i < 3; ++i)
        {
            made.place[i] = of_particle("particle.position", i);
            made.velocity[i] = of_particle("particle.velocity", i);
        }
        const Store::Entry* const place = e.particle.find("particle.position");
        made.has_place = place && (place->fixed || place->slot < Store::behind);
        const auto slot_of = [&](const std::string_view name) { return of_particle(name, 0).slot; };
        made.told = {slot_of("particle.id"), slot_of("particle.behind"), slot_of("particle.level"), slot_of("particle.signals"),
            slot_of("particle.signal_place"), slot_of("particle.signal_power")};
        for (const Renderer& renderer : made.renderers)
        {
            constexpr std::pair<std::string_view, float> sizes[]{{"particle.size", 0.7072f}, {"particle.ribbon_width", 0.5f}, {"particle.scale", 1.f},
                {"particle.light_radius", 1.f}, {"particle.decal_size", 0.8661f}, {"particle.size", 1.f}};
            if (is_of_cells(renderer.shown))
            {
                // The box holds them all; how far a sheet goes out of it is told in metres.
                Reach& reach = made.reach.emplace_back(Reach{{}, 1, renderer.settings.number("reach", 0)});
                reach.parts[0].bits = std::bit_cast<u32>(1.f);
                continue;
            }
            const auto [name, factor] = sizes[u32(renderer.shown)];
            Reach& reach = made.reach.emplace_back(Reach{{}, find_standard(name)->type.width, factor * renderer.settings.number("reach", 1)});
            for (u32 i = 0; i < reach.width; ++i)
                reach.parts[i] = of_particle(name, i);
        }
    }

    Layout channel_record(const std::string_view name) const
    {
        Layout made;
        const Block* const channel = m_library.channel(name);
        if (channel)
            for (const Property& property : channel->properties)
            {
                HandlerDraft of_channel{channel, {}, {}};
                of_channel.made.event = name;
                made.add(property.name, *field_of(of_channel, property.name));
            }
        return made;
    }

    void finish_instance(std::vector<Output> of_instance)
    {
        std::vector<Output> at_start;
        for (const Store::Entry& entry : m_instance.entries())
        {
            if (entry.slot >= Store::behind)
                continue;
            const std::string_view name = entry.name;
            if (begins(name, "before."))
            {
                const Store::Entry* const now = m_instance.find(name.substr(7));
                for (u32 i = 0; i < entry.type.width; ++i)
                    m_made->before.emplace_back(now->slot + i, entry.slot + i);
            }
            else if (begins(name, "user."))
                std::ranges::find(m_made->users, name, &User::name)->slot = entry.slot;
            else if (name.contains(".other."))
                continue;
            else if (name == "stage.turn")
                m_made->turn = entry.slot;
            else if (is_outside(name))
            {
                const bool of_engine = begins(name, "engine.");
                const auto names = standard_names();
                const auto standard = std::ranges::find(names, of_engine ? std::string(name) : std::format("emitter.{}", after_point(name)), &Standard::name);
                const EmitterDraft* const emitter = of_engine ? nullptr : emitter_named(name.substr(0, name.find('.')));
                m_made->told.push_back({u32(standard - names.begin()), entry.slot, emitter ? u32(emitter - m_emitters.data()) : no_slot});
            }
            else
            {
                if (m_start.script->all().contains(entry.name) || standard_of_instance(entry.name))
                {
                    const Value value = final_value(m_start, entry);
                    for (u32 i = 0; i < entry.type.width; ++i)
                        at_start.push_back({entry.slot + i, value.parts[i]});
                }
                if (m_update.script->all().contains(entry.name))
                    add_outputs(of_instance, *m_update.graph, entry, final_value(m_update, entry));
            }
        }
        m_made->instance = m_instance.layout();
        m_made->instance.slots = m_instance.slots();
        m_made->start = assemble(*m_start.graph, at_start, no_node);
        m_made->update = assemble(*m_update.graph, of_instance, no_node);
        m_made->state = kept_of("system.state");
        m_made->ends = m_made->state.slot != no_slot || std::ranges::all_of(m_emitters, [](const EmitterDraft& e) { return e.made.ends; });
    }

    // A pass that reads of other cells what it changes needs a second column for it.
    static void double_columns(Emitter& emitter, const u32 number)
    {
        for (Stage& stage : emitter.stages)
        {
            const Recipe& recipe = *stage.program.recipe;
            for (const Step& step : recipe.steps)
            {
                if (stage.in_place || step.op != Op::Call || (step.c != world_cells && step.c != world_sample && step.c != world_beside) || stage.program.argument_of(step, cells_grid) != number)
                    continue;
                for (u32 slot = stage.program.argument_of(step, cells_slot), end = slot + stage.program.argument_of(step, cells_width); slot < end; ++slot)
                {
                    if (!std::ranges::contains(recipe.writes, slot, &Recipe::Write::slot))
                        continue;
                    auto& doubled = emitter.grid->doubled;
                    auto found = std::ranges::find(doubled, slot);
                    if (found == doubled.end())
                        found = doubled.insert(found, slot);
                    if (const u32 place = u32(found - doubled.begin()); !std::ranges::contains(stage.turned, place))
                        stage.turned.push_back(place);
                }
            }
        }
    }

    // `halves` names the numbers for which sixteen bits are enough. One that nobody reads is not kept at all.
    void find_halves(Emitter& emitter)
    {
        for (const auto part : emitter.settings.text("halves") | std::views::split(','))
        {
            std::string_view name(part.begin(), part.end());
            name.remove_prefix(std::min(name.find_first_not_of(' '), name.size()));
            name = name.substr(0, name.find_last_not_of(' ') + 1);
            const Layout::Entry* const kept = emitter.particle.find(std::format("particle.{}", name));
            if (!kept)
                continue;
            if (kept->type.kind != Kind::Float)
                problem(m_text.place, std::format("'{}' of '{}' is no number that could be kept as a half", name, emitter.name));
            for (u32 i = 0; i < kept->type.width; ++i)
                emitter.grid->halves.push_back(kept->slot + i);
        }
        std::ranges::sort(emitter.grid->halves);
        emitter.grid->halves.erase(std::ranges::unique(emitter.grid->halves).begin(), emitter.grid->halves.end());
    }

public:
    Compiler(const Block& text, const std::string& file, const Library& library, std::vector<Problem>& problems)
        : m_text(text), m_file(file), m_library(library), m_problems(problems)
    {}

    std::unique_ptr<Effect> run()
    {
        const auto errors = [this] { return std::ranges::count(m_problems, false, &Problem::warning); };
        const auto before = errors();
        read_settings();
        read_kind();
        size_t count = 0;
        for (const Block& block : m_text.blocks)
            count += block.kind == "emitter" || block.kind == "grid";
        m_emitters.reserve(count);
        for (const Block& block : m_text.blocks)
            if (block.kind == "emitter" || block.kind == "grid")
            {
                EmitterDraft& e = m_emitters.emplace_back();
                e.made.name = block.name.substr(0, block.name.find(' '));
                if (e.made.name.empty() || !m_spaces.insert(e.made.name).second)
                    problem(block.place, std::format("'{}' cannot be the name of {} here", e.made.name, block.kind == "grid" ? "a grid" : "an emitter"));
                take_emitter(block, e, 0);
                read_emitter(e, block);
                find_asked(e);
            }
            else if (block.kind != "system.spawn" && block.kind != "system.update")
                problem(block.place, std::format("an effect has no '{}'", block.kind));
        for (EmitterDraft& e : m_emitters)
            find_others(e);
        for (EmitterDraft& e : m_emitters)
            for (HandlerDraft& handler : e.handlers)
            {
                read_handler(e, handler);
                if (handler.made.emitter == no_slot || std::ranges::find(automatic_events, handler.made.event) == std::end(automatic_events))
                    continue;
                std::set<const void*> seen;
                names_in(handler.text->statements, "event.", m_emitters[handler.made.emitter].told[handler.made.event], seen);
            }
        if (errors() != before)
            return nullptr;

        for (u32 round = 0;; ++round)
        {
            write_all();
            if (errors() != before)
                return nullptr;
            // One reads of another, and what it reads of him may need more of him.
            const auto read_by_others = [this] {
                size_t count = 0;
                for (const EmitterDraft& e : m_emitters)
                    count += e.read_by_others.size();
                return count;
            };
            for (size_t known = ~size_t(0); known != read_by_others();)
            {
                known = read_by_others();
                for (EmitterDraft& e : m_emitters)
                    find_needed(e);
            }
            for (EmitterDraft& e : m_emitters)
                find_fixed(e);
            find_kept_by_instances();
            bool settled = m_instance.end_round();
            for (EmitterDraft& e : m_emitters)
                settled &= e.particle.end_round();
            if (settled)
                break;
            if (round == most_rounds)
            {
                problem(m_text.place, "the programs of this effect depend on each other in a way that is not understood");
                return nullptr;
            }
        }

        std::vector<Output> of_instance;
        for (EmitterDraft& e : m_emitters)
            finish(e, of_instance);
        finish_instance(std::move(of_instance));
        if (errors() != before)
            return nullptr;
        for (const EmitterDraft& e : m_emitters)
            for (const Event& event : e.made.events)
                if (event.of_world && e.made.target == Target::Card)
                    problem(m_text.place, std::format("'{}' lives on the video card, which tells the world nothing: '{}'", e.made.name, event.name));
        if (errors() != before)
            return nullptr;
        for (EmitterDraft& e : m_emitters)
            m_made->emitters.push_back(std::move(e.made));
        for (Emitter& emitter : m_made->emitters)
        {
            std::erase_if(emitter.stages, [](const Stage& stage) { return stage.meets == Stage::Meets::Nobody && stage.program.empty(); });
            if (emitter.grid)
            {
                m_made->has_grids = true;
                double_columns(emitter, u32(&emitter - m_made->emitters.data()));
                for (const Stage& stage : emitter.stages)
                    if (stage.once && !stage.turned.empty())
                        problem(m_text.place, std::format("'{}' of '{}' runs once: it cannot change what it reads of other cells", stage.name, emitter.name));
                find_halves(emitter);
                if (emitter.grid->doubled.size() > 32)
                    problem(m_text.place, std::format("the passes of '{}' change more than 32 of the numbers they read of other cells", emitter.name));
            }
        }
        if (errors() != before)
            return nullptr;
        const auto asks_body = [](const Program& program) {
            return std::ranges::any_of(program->steps, [](const Step& step) { return step.op == Op::Call && step.c == world_body; });
        };
        for (const Emitter& emitter : m_made->emitters)
        {
            const bool asks = asks_body(emitter.spawn) || asks_body(emitter.update) || std::ranges::any_of(emitter.handlers, asks_body, &Handler::spawn) ||
                std::ranges::any_of(emitter.stages, asks_body, &Stage::program) || std::ranges::any_of(emitter.renderers, asks_body, &Renderer::program);
            m_made->asks_body |= asks;
            if (asks && emitter.target == Target::Card)
                m_made->body_points = std::max(m_made->body_points, std::clamp(std::bit_ceil(emitter.most), 64u, 1024u));
        }
        for (u32 i = 0; i < m_made->emitters.size(); ++i)
            if (m_made->emitters[i].target == Target::Card && !(m_made->emitters[i].card = card::make_kernels(*m_made, i)))
            {
                problem(m_text.place, std::string(tables::no_room));
                return nullptr;
            }
        return std::move(m_made);
    }
};
} // namespace

std::unique_ptr<Effect> compile(const Block& text, const std::string& file, const Library& library, std::vector<Problem>& problems)
{
    return Compiler(text, file, library, problems).run();
}
} // namespace effects

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xms_assets.h"
#include "xms_core.h"
#include "xms_luadata.h"
#include "xrCore/DiskFiles.h"
#include "xrCore/MotionFlags.h"

namespace XMS::Assets
{
namespace
{
// Version 1 is the only one of each kind so far: the chains are empty, and a step for version v
// goes at index v - 1 when version v + 1 comes.
constexpr int kTextureVersion = 1, kSoundVersion = 1, kSoundEventVersion = 1, kModelVersion = 1;
const LuaDataStep* const kTextureSteps = nullptr;
const LuaDataStep* const kSoundSteps = nullptr;
const LuaDataStep* const kSoundEventSteps = nullptr;
const LuaDataStep* const kModelSteps = nullptr;

struct Registry
{
    xr_map<xr_string, Texture> textures;
    xr_map<xr_string, Sound> sounds;
    xr_map<xr_string, SoundEvent> sound_events;
    xr_map<xr_string, Model> models;
};

Registry& registry()
{
    static Registry state;
    return state;
}

// The game's name of a thing: lower case, back slashes, no leading slash.
xr_string normal(const xr_string& text)
{
    xr_string out = text;
    for (char& c : out)
        c = c == '/' ? '\\' : char(tolower(u8(c)));
    const size_t first = out.find_first_not_of('\\');
    return first == xr_string::npos ? xr_string() : out.substr(first);
}

xr_string without_extension(const xr_string& path)
{
    const size_t dot = path.find_last_of('.');
    const size_t slash = path.find_last_of('\\');
    return dot != xr_string::npos && (slash == xr_string::npos || dot > slash) ? path.substr(0, dot) : path;
}

// The name of a sound: an extension that was written along is no part of it.
xr_string sound_name(const xr_string& text)
{
    xr_string name = normal(text);
    if (name.size() > 4 && name.ends_with(".ogg"))
        name.resize(name.size() - 4);
    return name;
}

// ---- the kinds ------------------------------------------------------------------

void parse_texture(const LuaValue& v, Texture& t)
{
    const xr_string use = normal(v.text("use"));
    t.described = use != "ui" && use != "cube" && use != "bump";

    if (const LuaValue* bump = v.get("bump"))
    {
        if (bump->type == LuaValue::Bool)
            t.bump = bump->b ? 1 : 0;
        else if (bump->type == LuaValue::Table)
        {
            t.bump = 1;
            // `texture` said, even empty, is the name a .thm gives: an empty one names no bump map
            t.bump_named = bump->get("texture") != nullptr;
            t.bump_name = normal(bump->text("texture"));
            t.parallax = bump->flag("parallax", false);
        }
    }

    if (const LuaValue* detail = v.get("detail"))
    {
        const xr_string on = detail->type == LuaValue::Table ? normal(detail->text("on")) : xr_string();
        if (detail->type == LuaValue::Bool && !detail->b)
            t.detail = 0;
        // a detail texture of no name, or one laid on nothing, is none - as a .thm says it
        else if (detail->type == LuaValue::Table && (detail->text("texture").empty() || on == "none"))
            t.detail = 0;
        else if (detail->type == LuaValue::Table)
        {
            t.detail = 1;
            t.detail_name = normal(detail->text("texture"));
            t.detail_scale = float(detail->number("scale", 1.0));
            // left out it is laid on the colour
            t.detail_diffuse = on != "bump";
            t.detail_bump = on == "bump" || on == "both";
        }
    }

    // A .thm names a pair of lighting models and a weight between them; the description names the
    // first of the pair, the weight moves towards the next.
    if (const LuaValue* material = v.get("material"))
    {
        constexpr pcstr pairs[] = {"oren_nayar", "blinn", "phong", "metal"};
        float base = -1.f;
        if (material->type == LuaValue::Number)
            base = float(material->n);
        else if (material->type == LuaValue::String)
            for (u32 i = 0; i < std::size(pairs); ++i)
                if (normal(material->s) == pairs[i])
                    base = float(i);
        if (base >= 0.f)
        {
            t.has_material = true;
            t.material = base + (material->type == LuaValue::String ? clampr(float(v.number("weight", 0.0)), 0.f, 1.f) : 0.f);
        }
    }
    else if (const LuaValue* weight = v.get("weight"); weight && weight->type == LuaValue::Number)
    {
        // a weight alone moves from the model a texture nobody describes has: "blinn"
        t.has_material = true;
        t.material = 1.f + clampr(float(weight->n), 0.f, 1.f);
    }
}

void parse_sound(const LuaValue& v, Sound& s)
{
    for (auto [key, has, value] : {std::tuple{"min_distance", &s.has_min, &s.min_distance},
             {"max_distance", &s.has_max, &s.max_distance}, {"volume", &s.has_volume, &s.volume},
             {"ai_distance", &s.has_ai, &s.ai_distance}})
        if (const LuaValue* x = v.get(key); x && x->type == LuaValue::Number)
        {
            *has = true;
            *value = float(x->n);
        }
    if (const LuaValue* type = v.get("type"))
    {
        if (type->type == LuaValue::String)
            s.type.push_back(normal(type->s));
        for (const LuaValue& word : type->arr)
            if (word.type == LuaValue::String)
                s.type.push_back(normal(word.s));
        s.has_type = type->type == LuaValue::String || type->type == LuaValue::Table;
    }
    // the streamer mode's: a key added within version 1, false and none when left out
    s.copyrighted = v.flag("copyrighted", false);
    s.streamer = sound_name(v.text("streamer"));
    // added within version 1 too
    s.rule = normal(v.text("rule"));
    s.bus = normal(v.text("bus"));
}

// A finite number of a list, else `fallback`.
float number_at(const LuaValue& list, size_t index, float fallback)
{
    if (index >= list.arr.size() || list.arr[index].type != LuaValue::Number)
        return fallback;
    const float value = float(list.arr[index].n);
    return std::isfinite(value) ? value : fallback;
}

float finite_number(const LuaValue& v, pcstr key, float fallback)
{
    const float value = float(v.number(key, fallback));
    return std::isfinite(value) ? value : fallback;
}

// `one` by itself, or every table of a list of them.
template <class Take>
void each_table(const LuaValue* one, Take take)
{
    if (!one || one->type != LuaValue::Table)
        return;
    if (one->get("by"))
        take(*one);
    else
        for (const LuaValue& row : one->arr)
            if (row.type == LuaValue::Table && row.get("by"))
                take(row);
}

void parse_curves(const LuaValue* v, float& plain, xr_vector<SoundEvent::Curve>& curves)
{
    if (v && v->type == LuaValue::Number && std::isfinite(float(v->n)))
        plain = std::max(float(v->n), 0.f);
    each_table(v, [&](const LuaValue& row) {
        SoundEvent::Curve curve{normal(row.text("by"))};
        for (const LuaValue& point : row.arr)
            if (point.type == LuaValue::Table && point.arr.size() >= 2)
                curve.points.push_back({number_at(point, 0, 0.f), std::max(number_at(point, 1, 1.f), 0.f)});
        std::ranges::stable_sort(curve.points, {}, [](const Fvector2& p) { return p.x; });
        if (!curve.by.empty() && !curve.points.empty())
            curves.push_back(std::move(curve));
    });
}

void parse_shape(const LuaValue& v, SoundEvent::Shape& shape)
{
    each_table(v.get("fade"), [&](const LuaValue& row) {
        SoundEvent::Fade fade{normal(row.text("by"))};
        if (const LuaValue* from = row.get("from"); from && from->type == LuaValue::Table)
            fade.in = {number_at(*from, 0, -flt_max), number_at(*from, 1, -flt_max)};
        if (const LuaValue* to = row.get("to"); to && to->type == LuaValue::Table)
            fade.out = {number_at(*to, 0, flt_max), number_at(*to, 1, flt_max)};
        if (!fade.by.empty())
            shape.fades.push_back(std::move(fade));
    });
    parse_curves(v.get("gain"), shape.gain, shape.gains);
    parse_curves(v.get("pitch"), shape.pitch, shape.pitches);
}

void parse_sound_event(const LuaValue& v, SoundEvent& e)
{
    e.bus = normal(v.text("bus"));
    e.ai_distance = finite_number(v, "ai_distance", e.ai_distance);
    e.min_distance = finite_number(v, "min_distance", e.min_distance);
    e.max_distance = finite_number(v, "max_distance", e.max_distance);
    e.settles = finite_number(v, "settles", e.settles);
    if (const LuaValue* settles = v.get("settles"); settles && settles->type == LuaValue::Table)
        for (const xr_string& number : settles->keys)
            e.settle[normal(number)] = finite_number(*settles, number.c_str(), e.settles);

    if (const LuaValue* layers = v.get("layers"))
        for (const LuaValue& row : layers->arr)
        {
            SoundEvent::Layer layer;
            if (row.type == LuaValue::Table)
                layer.sound = sound_name(row.text("sound"));
            if (layer.sound.empty())
            {
                Msg("! %s: a layer names no sound", e.file.c_str());
                continue;
            }
            parse_shape(row, layer.shape);
            layer.random_start = normal(row.text("start")) == "random";
            e.layers.push_back(std::move(layer));
        }

    if (const LuaValue* moments = v.get("moments"))
        for (const LuaValue& row : moments->arr)
        {
            SoundEvent::Moment moment;
            if (row.type == LuaValue::Table)
            {
                moment.when = normal(row.text("when"));
                if (xr_string sound = sound_name(row.text("sound")); !sound.empty())
                    moment.sounds.push_back(std::move(sound));
                if (const LuaValue* sounds = row.get("sounds"))
                    for (const LuaValue& sound : sounds->arr)
                        if (sound.type == LuaValue::String && !sound.s.empty())
                            moment.sounds.push_back(sound_name(sound.s));
            }
            if (moment.when.empty() || moment.sounds.empty())
            {
                Msg("! %s: a moment names no sound or does not say when it is", e.file.c_str());
                continue;
            }
            parse_shape(row, moment.shape);
            if (const LuaValue* vary = row.get("vary"); vary && vary->type == LuaValue::Table)
            {
                moment.vary_pitch = std::clamp(finite_number(*vary, "pitch", 0.f), 0.f, .5f);
                moment.vary_level = std::clamp(finite_number(*vary, "level", 0.f), 0.f, 24.f);
            }
            e.moments.push_back(std::move(moment));
        }
}

void parse_model(const LuaValue& v, Model& m)
{
    if (const LuaValue* surfaces = v.get("surfaces"))
        for (const LuaValue& row : surfaces->arr)
        {
            Surface s;
            if (row.type == LuaValue::Table)
            {
                s.texture = normal(row.text("texture"));
                s.shader = normal(row.text("shader"));
            }
            m.surfaces.push_back(s);
        }

    if (const LuaValue* bones = v.get("bones"))
        for (const LuaValue& row : bones->arr)
        {
            if (row.type != LuaValue::Table || row.text("name").empty())
                continue;
            Bone b;
            b.name = row.text("name");
            b.shape = normal(row.text("shape"));
            // a mass the physics can take: a number above zero, not an infinity
            if (const LuaValue* mass = row.get("mass");
                mass && mass->type == LuaValue::Number && std::isfinite(float(mass->n)) && mass->n > 0.0)
            {
                b.has_mass = true;
                b.mass = float(mass->n);
            }
            b.material = normal(row.text("material"));
            m.bones.push_back(b);
        }

    if (const LuaValue* animations = v.get("animations"))
        for (const LuaValue& row : animations->arr)
        {
            if (row.type != LuaValue::Table || row.text("name").empty())
                continue;
            Animation a;
            a.name = normal(row.text("name"));
            if (const LuaValue* speed = row.get("speed"); speed && speed->type == LuaValue::Number)
            {
                a.has_speed = true;
                a.speed = float(speed->n);
            }
            // `loop` is the motion's stop-at-end flag the other way round
            if (const LuaValue* loop = row.get("loop"); loop && loop->type == LuaValue::Bool)
                (loop->b ? a.clear : a.set) |= u16(esmStopAtEnd);
            for (auto [key, bit] : {std::pair{"no_mix", esmNoMix}, {"sync_part", esmSyncPart},
                     {"foot_steps", esmUseFootSteps}, {"root_mover", esmRootMover}, {"idle", esmIdle},
                     {"weapon_bone", esmUseWeaponBone}})
                if (const LuaValue* flag = row.get(key); flag && flag->type == LuaValue::Bool)
                    (flag->b ? a.set : a.clear) |= u16(bit);
            m.animations.push_back(a);
        }

    if (const LuaValue* userdata = v.get("userdata"); userdata && userdata->type == LuaValue::String)
    {
        m.has_userdata = true;
        m.userdata = userdata->s;
    }
}

// The table of the description in the file `path`; false, with a line of the log about `label`, when it is none.
bool read_description(const xr_string& path, const xr_string& label, pcstr header, int version,
    const LuaDataStep* steps, LuaValue& value)
{
    xr_string text, error;
    if (ReadDiskFile(path.c_str(), text) != DiskRead::Done)
        error = "cannot be read";
    else if (!ReadLuaData(text.c_str(), text.size(), value, error) || value.type != LuaValue::Table)
        error = error.empty() ? "a description returns one table" : error;
    else if (UpgradeLuaData(value, header, version, steps, true, error))
        return true;
    Msg("! %s: %s", label.c_str(), error.c_str());
    return false;
}

// Reads every description of one kind in one module into `into`; the number read.
template <class T, class Parse>
u32 read_kind(const Module& m, pcstr folder, pcstr mask, pcstr header, int version, const LuaDataStep* steps,
    xr_map<xr_string, T>& into, Parse parse)
{
    const xr_string dir = m.root + "gamedata\\" + folder + "\\";
    xr_vector<xr_string> files;
    ListFilesRelative(dir.c_str(), mask, true, files);
    u32 count = 0;
    for (const xr_string& rel : files)
    {
        const xr_string label = m.id + "\\gamedata\\" + folder + "\\" + rel;
        LuaValue value;
        if (!read_description(dir + rel, label, header, version, steps, value))
            continue;
        xr_string name = normal(value.text("name"));
        if (name.empty())
            name = normal(without_extension(rel));
        T item;
        item.file = label;
        parse(value, item);
        into[name] = std::move(item);
        ++count;
    }
    return count;
}

template <class T>
const T* find(const xr_map<xr_string, T>& map, pcstr name)
{
    if (map.empty() || !name || !*name)
        return nullptr;
    const auto it = map.find(normal(name));
    return it == map.end() ? nullptr : &it->second;
}
} // namespace

void Build()
{
    Registry& r = registry();
    u32 described_by = 0;
    for (const Module& m : Modules())
    {
        if (m.disabled)
            continue;
        const u32 count = read_kind(m, "textures", "*.texasset", "tex", kTextureVersion, kTextureSteps, r.textures,
                              parse_texture) +
            read_kind(m, "sounds", "*.sndasset", "snd", kSoundVersion, kSoundSteps, r.sounds, parse_sound) +
            read_kind(m, "sounds", "*.sndevent", "sndevent", kSoundEventVersion, kSoundEventSteps, r.sound_events,
                parse_sound_event) +
            read_kind(m, "meshes", "*.meshasset", "mesh", kModelVersion, kModelSteps, r.models, parse_model);
        described_by += count ? 1 : 0;
    }
    if (described_by)
        Msg("* [assets] %zu texture(s), %zu sound(s), %zu sound event(s), %zu model(s) described by %u module(s)",
            r.textures.size(), r.sounds.size(), r.sound_events.size(), r.models.size(), described_by);
}

bool ReadSoundEvent(pcstr path, SoundEvent& event)
{
    LuaValue value;
    if (!read_description(path, path, "sndevent", kSoundEventVersion, kSoundEventSteps, value))
        return false;
    event = {};
    event.file = path;
    parse_sound_event(value, event);
    return true;
}

const Texture* FindTexture(pcstr name) { return find(registry().textures, name); }
const Sound* FindSound(pcstr name) { return find(registry().sounds, name); }
const SoundEvent* FindSoundEvent(pcstr name) { return find(registry().sound_events, name); }
const Model* FindModel(pcstr name) { return find(registry().models, name); }
const xr_map<xr_string, Texture>& Textures() { return registry().textures; }
const xr_map<xr_string, Sound>& Sounds() { return registry().sounds; }

const Surface* FindSurface(pcstr visual_name, bool whole, const Model** model)
{
    if (registry().models.empty() || !visual_name)
        return nullptr;
    xr_string name = visual_name;
    size_t index = 1;
    if (const size_t colon = name.find(':'); colon != xr_string::npos)
    {
        // "<model>:<n>" is a child; a level of detail ("<model>:lod:1") or a child's child is no surface of it
        const xr_string number = name.substr(colon + 1);
        if (number.empty() || number.find_first_not_of("0123456789") != xr_string::npos)
            return nullptr;
        index = size_t(atoi(number.c_str()));
        name.resize(colon);
    }
    else if (!whole)
        return nullptr;
    const Model* found = FindModel(without_extension(normal(name)).c_str());
    if (!found || !index || index > found->surfaces.size())
        return nullptr;
    if (model)
        *model = found;
    return &found->surfaces[index - 1];
}
} // namespace XMS::Assets

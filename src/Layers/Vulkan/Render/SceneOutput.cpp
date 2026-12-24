// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "SceneOutput.h"

#include "Layers/Vulkan/Render/ResourceManager.h"

namespace xray::render::scene_output
{
namespace
{
constexpr std::string_view kStatesLinear = "#pragma hlsl 2021";
constexpr pcstr kEntry = "da_display_main";

const gvk::RenderTargetView* g_scene = nullptr; // while a stage is open

class SceneOutSetup : public R_constant_setup
{
public:
    explicit SceneOutSetup(bool light) : m_light(light ? 1.f : 0.f) {}
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, into_scene(cmd_list.get_RT(), g_scene) ? 1.f : 0.f, m_light, 0.f, 0.f);
    }

private:
    float m_light;
};
SceneOutSetup g_light(true);
SceneOutSetup g_share(false);

bool is_word(char c) { return isalnum(u8(c)) || c == '_'; }

// The text without its comments; line ends stay.
xr_string without_comments(std::string_view text)
{
    xr_string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i)
    {
        if (text.substr(i, 2) == "//")
        {
            i = std::min(text.find('\n', i), text.size());
            out += '\n';
        }
        else if (text.substr(i, 2) == "/*")
        {
            const size_t end = std::min(text.find("*/", i + 2), text.size());
            const auto lines = std::count(text.begin() + i, text.begin() + end, '\n');
            out.append(lines ? size_t(lines) : 1, lines ? '\n' : ' ');
            i = end + 1;
        }
        else
            out += text[i];
    }
    return out;
}

// The names of a function's parameters, as a call hands them on.
xr_string arguments(std::string_view parameters)
{
    xr_string out;
    int depth = 0;
    bool named = false; // past the name: a semantic, an array's size
    std::string_view name;
    const auto put = [&]
    {
        if (!name.empty() && name != "void")
        {
            if (!out.empty())
                out += ", ";
            out.append(name.data(), name.size());
        }
        name = {};
        named = false;
    };
    for (size_t i = 0; i < parameters.size(); ++i)
    {
        const char c = parameters[i];
        if (c == '<' || c == '(' || c == '[')
        {
            named |= c == '[';
            ++depth;
        }
        else if (c == '>' || c == ')' || c == ']')
            --depth;
        else if (depth)
            continue;
        else if (c == ':' || c == '=')
            named = true;
        else if (c == ',')
            put();
        else if (is_word(c))
        {
            const size_t begin = i;
            while (i + 1 < parameters.size() && is_word(parameters[i + 1]))
                ++i;
            if (!named)
                name = parameters.substr(begin, i + 1 - begin);
        }
    }
    put();
    return out;
}

size_t skip_space(std::string_view text, size_t at)
{
    while (at < text.size() && isspace(u8(text[at])))
        ++at;
    return at;
}

std::string_view word_at(std::string_view text, size_t at)
{
    size_t end = at;
    while (end < text.size() && is_word(text[end]))
        ++end;
    return text.substr(at, end - at);
}

// Whether the shader takes its light from the engine's tonemap(): it calls the name and does not define it.
bool calls_tonemap(std::string_view text)
{
    constexpr std::string_view name = "tonemap";
    bool called = false;
    for (size_t at = 0; (at = text.find(name, at)) != std::string_view::npos; at += name.size())
    {
        const size_t open = skip_space(text, at + name.size());
        if ((at && is_word(text[at - 1])) || open >= text.size() || text[open] != '(')
            continue;
        size_t end = at;
        while (end && isspace(u8(text[end - 1])))
            --end;
        size_t begin = end;
        while (begin && is_word(text[begin - 1]))
            --begin;
        // A word right before the name is the type of a definition, #define, or the return of a value the engine's lacks.
        if (const std::string_view before = text.substr(begin, end - begin); !before.empty() && before != "else" && before != "do")
            return false;
        called = true;
    }
    return called;
}

bool is_colour_semantic(std::string_view word)
{
    for (const std::string_view semantic : {"SV_Target", "SV_Target0", "COLOR", "COLOR0"})
    {
        if (word.size() == semantic.size() && _strnicmp(word.data(), semantic.data(), word.size()) == 0)
            return true;
    }
    return false;
}
} // namespace

bool wrap(std::string_view source, xr_string& out)
{
    if (source.find(kStatesLinear) != std::string_view::npos)
        return false;

    const xr_string plain = without_comments(source);
    const std::string_view text(plain.data(), plain.size());
    const pcstr output = calls_tonemap(text) ? "da_scene_output_light(" : "da_scene_output(";
    xr_string result = "#include \"da_scene_output.h\"\n#line 1\n";
    size_t copied = 0, statement = 0;
    bool found = false;
    std::string_view type; // the word before the current one
    for (size_t i = 0; i < text.size();)
    {
        const char c = text[i];
        if (c == '#')
        {
            // A directive with the lines it goes on over.
            size_t end = text.find('\n', i);
            while (end != std::string_view::npos && end && text[end - 1 - (text[end - 1] == '\r')] == '\\')
                end = text.find('\n', end + 1);
            i = statement = end == std::string_view::npos ? text.size() : end + 1;
            type = {};
            continue;
        }
        if (!is_word(c))
        {
            if (c == ';' || c == '}')
                statement = i + 1;
            if (!isspace(u8(c)))
                type = {};
            ++i;
            continue;
        }
        const std::string_view word = word_at(text, i);
        const size_t open = skip_space(text, i + word.size());
        if (word != "main" || (type != "float4" && type != "half4") || open >= text.size() || text[open] != '(')
        {
            type = word;
            i += word.size();
            continue;
        }

        size_t close = open + 1;
        for (int depth = 1; close < text.size() && (depth += text[close] == '(' ? 1 : text[close] == ')' ? -1 : 0) > 0;)
            ++close;
        if (close >= text.size())
            return false;
        const std::string_view parameters = text.substr(open + 1, close - open - 1);
        const size_t colon = skip_space(text, close + 1);
        const size_t semantic = colon < text.size() && text[colon] == ':' ? skip_space(text, colon + 1) : text.size();
        const std::string_view returned = word_at(text, semantic);
        if (!is_colour_semantic(returned) || parameters.find('#') != std::string_view::npos)
            return false;

        xr_string line(parameters.data(), parameters.size());
        std::replace_if(line.begin(), line.end(), [](char p) { return p == '\n' || p == '\r'; }, ' ');
        const xr_string signature = xr_string("float4 ") + kEntry + "(" + line + ")";
        const size_t body = semantic + returned.size();
        result.append(text.data() + copied, statement - copied);
        result += signature + "; ";
        result.append(text.data() + statement, body - statement);
        result += xr_string(" { return ") + output + kEntry + "(" + arguments(line) + ")); } " + signature;
        copied = i = statement = body;
        type = {};
        found = true;
    }
    if (!found)
        return false;
    result.append(text.data() + copied, text.size() - copied);
    out = std::move(result);
    return true;
}

void register_constants(CResourceManager& resources) { resources.RegisterConstantSetup("da_scene_out", &g_light); }

R_constant_setup* share_setup() { return &g_share; }

void target_changed(CBackend& cmd_list)
{
    if (!g_scene)
        return;
    if (R_constant* out = cmd_list.get_c("da_scene_out"); out && out->handler)
        out->handler->setup(cmd_list, out);
}

// The constants of a table are set when it is bound, so the table in place is dropped where the stage turns.
Stage::Stage(CBackend& cmd_list, const gvk::RenderTargetView* scene) : m_cmd_list(cmd_list)
{
    g_scene = scene;
    m_cmd_list.set_Constants(nullptr);
}

Stage::~Stage()
{
    g_scene = nullptr;
    m_cmd_list.set_Constants(nullptr);
}
} // namespace xray::render::scene_output

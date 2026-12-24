// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "gvk_shader_display.h"

#include "gvk_shader_permutation.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <vector>

namespace gvk::shader
{
namespace
{
constexpr std::string_view kStatesLinear = "#pragma hlsl 2021";
constexpr const char* kEntry = "da_display_main";
constexpr int kIncludeDepth = 8; // of shaders that set one another up
// The names by which the scene is read, and what the traced reflections found in it.
constexpr std::string_view kPictures[] = { "s_image", "sScene", "s_rt_refl" };

bool states_linear(std::string_view text) { return text.find(kStatesLinear) != std::string_view::npos; }

bool is_space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }
bool is_word(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

// The text without its comments; line ends stay.
std::string without_comments(std::string_view text)
{
    std::string out;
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
std::string arguments(std::string_view parameters)
{
    std::string out;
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
    while (at < text.size() && is_space(text[at]))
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

// The place after a directive, with the lines it goes on over.
size_t skip_directive(std::string_view text, size_t at)
{
    size_t end = text.find('\n', at);
    while (end != std::string_view::npos && end && text[end - 1 - (text[end - 1] == '\r')] == '\\')
        end = text.find('\n', end + 1);
    return end == std::string_view::npos ? text.size() : end + 1;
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
        while (end && is_space(text[end - 1]))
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
    const auto lower = [](const char c) { return std::tolower(static_cast<unsigned char>(c)); };
    for (const std::string_view semantic : {"SV_Target", "SV_Target0", "COLOR", "COLOR0"})
    {
        if (std::ranges::equal(word, semantic, {}, lower, lower))
            return true;
    }
    return false;
}

bool is_colour_type(std::string_view word) { return word == "float4" || word == "half4"; }

// The member of the first target in a structure of the text. Empty for a structure without one, for one whose branches name
// it differently, and for a name the text defines no structure of.
std::string_view colour_member(std::string_view text, std::string_view structure)
{
    constexpr std::string_view keyword = "struct";
    std::string_view found;
    for (size_t at = 0; (at = text.find(keyword, at)) != std::string_view::npos;)
    {
        const bool whole = !at || !is_word(text[at - 1]);
        at += keyword.size();
        const size_t name = skip_space(text, at);
        if (!whole || name == at || word_at(text, name) != structure)
            continue;
        at = skip_space(text, name + structure.size());
        if (at >= text.size() || text[at] != '{')
            continue;

        std::string_view type, member;
        bool named = false; // past the name: the semantic
        for (++at; at < text.size() && text[at] != '}';)
        {
            const char c = text[at];
            if (is_word(c))
            {
                const std::string_view word = word_at(text, at);
                if (!named)
                {
                    type = member;
                    member = word;
                }
                else if (is_colour_semantic(word))
                {
                    if (!is_colour_type(type) || (!found.empty() && found != member))
                        return {};
                    found = member;
                }
                at += word.size();
                continue;
            }
            if (c == ':')
                named = true;
            else if (c == ';' || c == '#')
            {
                type = member = {};
                named = false;
            }
            at = c == '#' ? skip_directive(text, at) : at + 1;
        }
    }
    return found;
}

bool has_entry(std::string_view text)
{
    constexpr std::string_view name = "main";
    for (size_t at = 0; (at = text.find(name, at)) != std::string_view::npos; at += name.size())
    {
        const size_t open = skip_space(text, at + name.size());
        if ((!at || !is_word(text[at - 1])) && open < text.size() && text[open] == '(')
            return true;
    }
    return false;
}

struct IncludedShader
{
    size_t begin = 0, end = 0; // of the directive in the text that has it
    std::string source;
};

// The pixel shaders the text includes, conditions aside. A name with a folder in it is left to the compiler: the shader's own
// includes are looked for from there.
std::vector<IncludedShader> included_shaders(std::string_view text, const Sources& sources)
{
    std::vector<IncludedShader> found;
    for (size_t at = 0; (at = text.find('#', at)) != std::string_view::npos;)
    {
        IncludedShader shader{ at, skip_directive(text, at), {} };
        const size_t word = skip_space(text, at + 1);
        at = shader.end;
        if (word_at(text, word) != "include")
            continue;
        const size_t quote = skip_space(text, word + 7);
        if (quote >= shader.end || (text[quote] != '"' && text[quote] != '<'))
            continue;
        const size_t close = text.find(text[quote] == '"' ? '"' : '>', quote + 1);
        if (close >= shader.end)
            continue;
        const std::string_view name = text.substr(quote + 1, close - quote - 1);
        const std::string path = SourcePath(name);
        if (name.find_first_of("/\\") == std::string_view::npos && path.ends_with(".ps") && sources.read(path, shader.source))
            found.push_back(std::move(shader));
    }
    return found;
}

// Whether a text without its comments reads a picture of the scene; one that only declares it does not.
bool reads_picture(std::string_view text)
{
    for (const std::string_view name : kPictures)
    {
        for (size_t at = 0; (at = text.find(name, at)) != std::string_view::npos; at += name.size())
        {
            const size_t next = skip_space(text, at + name.size());
            if ((!at || !is_word(text[at - 1])) && word_at(text, at) == name && next < text.size() && text[next] != ';' &&
                text[next] != ':')
                return true;
        }
    }
    return false;
}

// Whether a file the shader includes, conditions aside, reads the scene and states no light.
bool includes_read_displayed(std::string_view source, const Sources& sources)
{
    const std::vector<std::shared_ptr<const SourceFile>> files = sources.closure({}, source);
    return std::any_of(files.begin() + 1, files.end(), [&sources](const std::shared_ptr<const SourceFile>& file) {
        const auto named = [&file](std::string_view picture) { return file->names(picture); };
        std::string text;
        return std::any_of(std::begin(kPictures), std::end(kPictures), named) && sources.read(file->path, text) &&
            !states_linear(text) && reads_picture(without_comments(text));
    });
}

// Whether every entry the text leads to states light. Empty for a text that leads to none.
std::optional<bool> states_light(std::string_view source, const Sources& sources, int depth)
{
    const std::string text = without_comments(source);
    if (has_entry(text))
        return states_linear(source);
    if (depth == kIncludeDepth)
        return {};
    std::optional<bool> all;
    for (const IncludedShader& shader : included_shaders(text, sources))
    {
        if (const std::optional<bool> stated = states_light(shader.source, sources, depth + 1))
            all = *stated && all.value_or(true);
    }
    return all;
}

// The text with a new entry around its own.
bool wrap_entry(std::string_view text, std::string& out)
{
    const char* output = calls_tonemap(text) ? "da_scene_output_light(" : "da_scene_output(";
    std::string result = "#include \"da_scene_output.h\"\n#line 1\n";
    size_t copied = 0, statement = 0;
    bool found = false;
    std::string_view type; // the word before the current one
    for (size_t i = 0; i < text.size();)
    {
        const char c = text[i];
        if (c == '#')
        {
            i = statement = skip_directive(text, i);
            type = {};
            continue;
        }
        if (!is_word(c))
        {
            if (c == ';' || c == '}')
                statement = i + 1;
            if (!is_space(c))
                type = {};
            ++i;
            continue;
        }
        const std::string_view word = word_at(text, i);
        const size_t open = skip_space(text, i + word.size());
        const bool entry = word == "main" && !type.empty() && open < text.size() && text[open] == '(';
        const bool colour = entry && is_colour_type(type);
        const std::string_view member = entry && !colour ? colour_member(text, type) : std::string_view();
        if (!colour && member.empty())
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
        if (parameters.find('#') != std::string_view::npos)
            return false;
        size_t body = close + 1;
        if (colour)
        {
            const size_t colon = skip_space(text, body);
            const size_t semantic = colon < text.size() && text[colon] == ':' ? skip_space(text, colon + 1) : text.size();
            const std::string_view returned = word_at(text, semantic);
            if (!is_colour_semantic(returned))
                return false;
            body = semantic + returned.size();
        }

        std::string line(parameters.data(), parameters.size());
        std::replace_if(line.begin(), line.end(), [](char p) { return p == '\n' || p == '\r'; }, ' ');
        const std::string returns(colour ? std::string_view("float4") : type);
        const std::string signature = returns + " " + kEntry + "(" + line + ")";
        const std::string call = std::string(kEntry) + "(" + arguments(line) + ")";
        result.append(text.data() + copied, statement - copied);
        result += signature + "; ";
        result.append(text.data() + statement, body - statement);
        if (colour)
            result += std::string(" { return ") + output + call + "); } ";
        else
        {
            const std::string target = "da_display_out." + std::string(member);
            result += " { " + returns + " da_display_out = " + call + "; " + target + " = " + output + target + "); return da_display_out; } ";
        }
        result += signature;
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

bool take_into_scene(std::string_view source, const Sources& sources, std::string& out, int depth)
{
    const std::string text = without_comments(source);
    if (has_entry(text))
        return !states_linear(source) && wrap_entry(text, out);
    if (depth == kIncludeDepth)
        return false;

    // The shaders it includes take the places of their directives.
    std::string result;
    size_t copied = 0;
    for (const IncludedShader& shader : included_shaders(text, sources))
    {
        std::string wrapped;
        if (!take_into_scene(shader.source, sources, wrapped, depth + 1))
            continue;
        result.append(text, copied, shader.begin - copied);
        result += wrapped;
        copied = shader.end;
        result += "\n#line " + std::to_string(std::count(text.begin(), text.begin() + copied, '\n') + 1) + "\n";
    }
    if (!copied)
        return false;
    result.append(text, copied);
    // The language is the one of the file with the entry.
    for (size_t at = 0; (at = result.find(kStatesLinear, at)) != std::string::npos;)
        result.erase(at, kStatesLinear.size());
    out = std::move(result);
    return true;
}
} // namespace

bool StatesLight(std::string_view source, const Sources& sources)
{
    return states_light(source, sources, 0).value_or(states_linear(source)) && !includes_read_displayed(source, sources);
}

bool TakeIntoScene(std::string_view source, const Sources& sources, std::string& out)
{
    std::string converted;
    if (!take_into_scene(source, sources, converted, 0))
    {
        if (!includes_read_displayed(source, sources))
            return false;
        converted.assign(source);
    }
    out = "#define DA_SCENE_DISPLAYED\n#line 1\n" + converted;
    return true;
}
} // namespace gvk::shader

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "gvk_shader_display.h"

#include "gvk_shader_permutation.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <initializer_list>
#include <unordered_map>
#include <vector>

namespace gvk::shader
{
namespace
{
constexpr std::string_view kStatesLinear = "#pragma hlsl 2021";
constexpr const char* kEntry = "da_display_main";
// What the shaders call the pictures of the scene.
constexpr std::string_view kPictures[] = {"s_image", "sScene", "s_rt_refl"};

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
        else if (text[i] == '"')
        {
            // The name of an include may hold what looks like a comment.
            const size_t end = std::min(text.find_first_of("\"\n", i + 1), text.size() - 1);
            out.append(text.substr(i, end + 1 - i));
            i = end;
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

std::string folder_of(const std::string& path) { return path.substr(0, path.find_last_of('/') + 1); }

// Whether a file names a picture of the scene without stating today's language: if it reads one, it expects a display's
// colour there.
bool names_display_picture(const SourceFile& file)
{
    return !file.names("hlsl") &&
        std::ranges::any_of(kPictures, [&file](std::string_view picture) { return file.names(picture); });
}

// Whether a file behind another one expects a display's colour in the scene. `seen` holds the files looked through.
bool includes_expect_display(Sources& sources, const std::string& folder, const SourceFile& from, std::vector<std::string>& seen)
{
    for (const std::string& name : from.includes)
    {
        const std::string path = sources.included(folder, name);
        if (path.empty() || std::ranges::find(seen, path) != seen.end())
            continue;
        seen.push_back(path);
        const std::shared_ptr<const SourceFile> file = sources.file(path);
        if (!file)
            continue;
        if (std::string text; names_display_picture(*file) && sources.read(path, text) && reads_picture(without_comments(text)))
            return true;
        if (includes_expect_display(sources, folder_of(path), *file, seen))
            return true;
    }
    return false;
}

bool expects_display(Sources& sources, std::string_view source)
{
    const SourceFile file = ScanSource(source);
    std::vector<std::string> seen;
    return (names_display_picture(file) && reads_picture(without_comments(source))) ||
        includes_expect_display(sources, {}, file, seen);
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

// Where the directive at `at` ends, with the lines it goes on over.
size_t directive_end(std::string_view text, size_t at)
{
    size_t end = text.find('\n', at);
    while (end != std::string_view::npos && end && text[end - 1 - (text[end - 1] == '\r')] == '\\')
        end = text.find('\n', end + 1);
    return end == std::string_view::npos ? text.size() : end + 1;
}

// The member of a structure that is the colour of the first target; empty when the text defines no such structure.
std::string_view colour_member(std::string_view text, std::string_view structure)
{
    constexpr std::string_view keyword = "struct";
    for (size_t at = 0; (at = text.find(keyword, at)) != std::string_view::npos;)
    {
        const bool whole = !at || !is_word(text[at - 1]);
        at += keyword.size();
        const size_t name = skip_space(text, at);
        if (!whole || name == at || word_at(text, name) != structure)
            continue;
        size_t i = skip_space(text, name + structure.size());
        if (i >= text.size() || text[i] != '{')
            continue;
        for (const size_t end = std::min(text.find('}', i), text.size()); i < end;)
        {
            const std::string_view type = word_at(text, i);
            i += std::max<size_t>(type.size(), 1);
            if (type != "float4" && type != "half4")
                continue;
            const size_t begin = skip_space(text, i);
            const std::string_view member = word_at(text, begin);
            const size_t colon = skip_space(text, begin + member.size());
            if (colon < end && text[colon] == ':' && is_colour_semantic(word_at(text, skip_space(text, colon + 1))))
                return member;
        }
    }
    return {};
}

// The entries of a pixel shader, in its own text and in the files it includes.
class SceneEntries
{
public:
    // `display_pictures`: the shader works in a display's colours whatever the file of its entry states.
    SceneEntries(Sources& sources, bool display_pictures) : m_sources(sources), m_display_pictures(display_pictures) {}

    // The text of a file with every entry that writes a display's colour led into the scene, the file of such an entry in
    // the place of its #include. False, and `out` is left as it is, when no entry of the file or behind it is led.
    // `folder` is where the file's includes are looked for first.
    bool lead(const std::string& path, const std::string& folder, std::string_view source, std::string& out);

    bool display = false; // some entry's file does not state today's language, led or not

private:
    // Whether a file, or one that it includes, names an entry.
    bool behind(const std::string& path);
    bool lead_included(const std::string& path, std::string& out);

    Sources& m_sources;
    bool m_display_pictures;
    std::unordered_map<std::string, bool> m_behind;
    std::vector<std::string> m_open; // from the shader to the file being read
};

bool SceneEntries::behind(const std::string& path)
{
    // A file being looked through counts as one without an entry: it may include itself.
    if (const auto [known, first] = m_behind.try_emplace(path, false); !first)
        return known->second;
    const std::shared_ptr<const SourceFile> file = m_sources.file(path);
    bool found = file && file->names("main");
    for (size_t i = 0; file && !found && i < file->includes.size(); ++i)
    {
        const std::string included = m_sources.included(folder_of(path), file->includes[i]);
        found = !included.empty() && behind(included);
    }
    m_behind[path] = found;
    return found;
}

bool SceneEntries::lead_included(const std::string& path, std::string& out)
{
    std::string source, text;
    if (!behind(path) || std::ranges::find(m_open, path) != m_open.end() || !m_sources.read(path, source) ||
        !lead(path, folder_of(path), source, text))
        return false;
    out += "#line 1 \"" + path + "\"\n" + text;
    return true;
}

bool SceneEntries::lead(const std::string& path, const std::string& folder, std::string_view source, std::string& out)
{
    const std::string plain = without_comments(source);
    const std::string_view text(plain.data(), plain.size());
    const bool states_linear = text.find(kStatesLinear) != std::string_view::npos;
    const bool light = states_linear && !m_display_pictures;
    const std::string output = calls_tonemap(text) ? "da_scene_output_light(" : "da_scene_output(";
    std::string result;
    size_t copied = 0, statement = 0;
    bool led = false;
    std::string_view type; // the word before the current one
    m_open.push_back(path);
    for (size_t i = 0; i < text.size();)
    {
        const char c = text[i];
        if (c == '#')
        {
            const size_t end = directive_end(text, i);
            const std::string_view name = IncludeName(text.substr(i + 1, end - i - 1));
            const std::string file = name.empty() ? std::string() : m_sources.included(folder, std::string(name));
            if (std::string entry; !file.empty() && lead_included(file, entry))
            {
                result.append(text.data() + copied, i - copied);
                result += entry + "\n#line " + std::to_string(1 + std::count(text.begin(), text.begin() + end, '\n')) + " \"" +
                    path + "\"\n";
                copied = end;
                led = true;
            }
            else if (!file.empty() && !folder.empty())
            {
                // The text goes into a file of the shader folder.
                result.append(text.data() + copied, i - copied);
                result += "#include \"" + file + "\"\n";
                copied = end;
            }
            i = statement = end;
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
        if (light || word != "main" || type.empty() || open >= text.size() || text[open] != '(')
        {
            type = word;
            i += word.size();
            continue;
        }

        display |= !states_linear;
        const bool colour = type == "float4" || type == "half4";
        const std::string member(colour ? std::string_view() : colour_member(text, type));
        if (!colour && member.empty())
        {
            type = word;
            i += word.size();
            continue;
        }
        size_t close = open + 1;
        for (int depth = 1; close < text.size() && (depth += text[close] == '(' ? 1 : text[close] == ')' ? -1 : 0) > 0;)
            ++close;
        const std::string_view parameters = text.substr(open + 1, close - open - 1);
        size_t body = close + 1;
        bool handed = close < text.size() && parameters.find('#') == std::string_view::npos;
        if (colour && handed)
        {
            const size_t colon = skip_space(text, body);
            const size_t semantic = colon < text.size() && text[colon] == ':' ? skip_space(text, colon + 1) : text.size();
            const std::string_view returned = word_at(text, semantic);
            handed = is_colour_semantic(returned);
            body = semantic + returned.size();
        }
        if (!handed)
        {
            m_open.pop_back();
            return false;
        }

        std::string line(parameters.data(), parameters.size());
        std::replace_if(line.begin(), line.end(), [](char p) { return p == '\n' || p == '\r'; }, ' ');
        const std::string returned = colour ? "float4" : std::string(type);
        const std::string signature = returned + " " + kEntry + "(" + line + ")";
        const std::string call = std::string(kEntry) + "(" + arguments(line) + ")";
        result.append(text.data() + copied, statement - copied);
        result += signature + "; ";
        result.append(text.data() + statement, body - statement);
        if (colour)
            result += " { return " + output + call + "); } ";
        else
        {
            result += " { " + returned + " da_display_out = " + call + "; da_display_out." + member + " = " + output +
                "da_display_out." + member + "); return da_display_out; } ";
        }
        result += signature;
        copied = i = statement = body;
        type = {};
        led = true;
    }
    m_open.pop_back();
    if (!led)
        return false;
    result.append(text.data() + copied, text.size() - copied);
    out = std::move(result);
    return true;
}
} // namespace

SceneShader TakeIntoScene(const std::string& path, std::string_view source, Sources& sources)
{
    SceneEntries entries(sources, expects_display(sources, source));
    SceneShader shader;
    if (entries.lead(path, {}, source, shader.source))
    {
        // A file that states today's language around an entry that does not is compiled in the entry's.
        for (size_t at = 0; (at = shader.source.find(kStatesLinear, at)) != std::string::npos;)
            shader.source.erase(at, kStatesLinear.size());
        shader.source.insert(0, "#include \"da_scene_output.h\"\n#line 1\n");
    }
    shader.display = entries.display || !shader.source.empty();
    return shader;
}
} // namespace gvk::shader

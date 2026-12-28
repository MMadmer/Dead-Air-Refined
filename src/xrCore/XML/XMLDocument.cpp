#include "stdafx.h"

#include "XMLDocument.hpp"
#include "ModScript.h"
#include "XmlLayers.h"
#include "xrCore/XMS/xms_xml.h"

pcstr UI_PATH = UI_PATH_DEFAULT;
pcstr UI_PATH_WITH_DELIMITER = UI_PATH_DEFAULT_WITH_DELIMITER;

void XMLDocument::ClearInternal()
{
    m_root = m_pLocalRoot = nullptr;
    m_tree.reset();
}

void XMLDocument::ReadFrom(std::shared_ptr<XmlTree> tree, pcstr file_name)
{
    m_tree = std::move(tree);
    m_root = m_tree->Root();
    m_pLocalRoot = nullptr;
    xr_strcpy(m_xml_file_name, file_name);
}

XmlTree& XMLDocument::EditTree()
{
    if (m_tree.use_count() != 1)
    {
        auto own = std::make_shared<XmlTree>();
        if (m_tree)
            own->CopyFrom(*m_tree);
        m_tree = std::move(own);
        m_root = m_tree->Root();
        m_pLocalRoot = nullptr;
    }
    return *m_tree;
}

namespace
{
constexpr std::string_view IncludeTag = "#include";
constexpr size_t MaxIncludeName = 1024;
constexpr u8 MaxIncludeDepth = 128;

constexpr bool IsLineEnd(const char c) { return c == '\r' || c == '\n'; }

std::string_view SkipBlanks(std::string_view text)
{
    const size_t start = text.find_first_not_of(" \t");
    return start == text.npos ? std::string_view{} : text.substr(start);
}

// The files of an XML document put together: a line of the form #include "name" gives way to the file it names.
class Composer
{
public:
    Composer(XMLDocument& document, pcstr path, const bool fatal) : m_document(document), m_path(path), m_fatal(fatal) {}

    void Add(const IReader& file, const u8 depth = 0)
    {
        // Files that include each other in a circle
        if (depth >= MaxIncludeDepth)
        {
            R_ASSERT3(!m_fatal, "XML file[%s] parsing failed. Maximum include depth reached (> 128)", m_path);
            Msg("! XML file[%s] parsing failed. Maximum include depth reached (> 128)", m_path);
            return;
        }

        std::string_view rest{ static_cast<pcstr>(file.pointer()), size_t(file.length()) };
        m_text.reserve(m_text.size() + rest.size() + 1);
        while (!rest.empty())
        {
            const size_t end = std::ranges::find_if(rest, IsLineEnd) - rest.begin();
            const std::string_view line = rest.substr(0, end);
            rest.remove_prefix(end);
            rest.remove_prefix(std::ranges::find_if_not(rest, IsLineEnd) - rest.begin());

            if (const std::string_view start = SkipBlanks(line); start.starts_with(IncludeTag))
            {
                if (!Include(SkipBlanks(start.substr(IncludeTag.size())), line, depth))
                    return;
                continue;
            }
            m_text += line.substr(0, line.find('\0'));
            m_text += "\r\n";
        }
    }

    pcstr Text() const { return m_text.c_str(); }

private:
    // False when the file it names is not there: what follows is not read then.
    bool Include(std::string_view name, std::string_view line, const u8 depth)
    {
        const bool quoted = name.starts_with('"');
        name = quoted ? name.substr(1, name.find('"', 1) - 1) : name;
        if (!quoted || name.empty() || name.size() > MaxIncludeName)
        {
            const xr_string text{ line };
            R_ASSERT4(!m_fatal, "XML file[%s] invalid include directive: '%s'", m_path, text.c_str());
            Msg("! XML file[%s] invalid include directive: '%s'", m_path, text.c_str());
            return true;
        }

        const xr_string file_name{ name };
        IReader* file = Open(file_name.c_str(), UI_PATH, UI_PATH, UI_PATH_WITH_DELIMITER);
        if (!file)
            file = Open(file_name.c_str(), UI_PATH_DEFAULT_WITH_DELIMITER, UI_PATH, UI_PATH_WITH_DELIMITER);
        if (!file)
            file = Open(file_name.c_str(), UI_PATH_DEFAULT_WITH_DELIMITER, UI_PATH_DEFAULT, UI_PATH_DEFAULT_WITH_DELIMITER);
        if (!file)
            file = FS.r_open(m_path, file_name.c_str());
        if (!file)
        {
            R_ASSERT4(!m_fatal, "XML file[%s] parsing failed. Can't find include file: [%s]", m_path, file_name.c_str());
            Msg("! XML file[%s] parsing failed. Can't find include file: [%s]", m_path, file_name.c_str());
            return false;
        }

        Add(*file, depth + 1);
        FS.r_close(file);
        return true;
    }

    // A file of a UI folder, under the name the document gives it.
    IReader* Open(pcstr name, pcstr folder, pcstr ui_path, pcstr ui_path_delimited)
    {
        const pcstr delimiter = strchr(name, _DELIMITER);
        if (!delimiter || 0 != strncmp(name, folder, xr_strlen(folder)))
            return nullptr;
        string_path full;
        strconcat(full, ui_path_delimited, m_document.correct_file_name(ui_path, delimiter + 1).c_str());
        return FS.r_open(m_path, full);
    }

    XMLDocument& m_document;
    pcstr m_path;
    bool m_fatal;
    xr_string m_text;
};

std::shared_ptr<XmlTree> read_version(XMLDocument& document, pcstr path, const CLocatorAPI::file& version)
{
    auto tree = std::make_shared<XmlTree>();
    if (IReader* file = FS.r_open(version))
    {
        Composer text{ document, path, false };
        text.Add(*file);
        FS.r_close(file);
        tree->Parse(text.Text());
    }
    return tree;
}
} // namespace

bool XMLDocument::Load(pcstr path_alias, pcstr path, pcstr xml_filename, bool fatal)
{
    shared_str fn = correct_file_name(path, xml_filename);

    string_path str;
    xr_sprintf(str, "%s" DELIMITER "%s", path, fn.c_str());
    return Load(path_alias, str, fatal);
}

// Try to load from the first path, and if it's failed then try the second one
bool XMLDocument::Load(pcstr path_alias, pcstr path, pcstr path2, pcstr xml_filename, bool fatal /*= true*/)
{
    shared_str fn = correct_file_name(path, xml_filename);

    string_path str;
    xr_sprintf(str, "%s" DELIMITER "%s", path, fn.c_str());
    if (Load(path_alias, str, false))
        return true;

    fn = correct_file_name(path2, xml_filename);
    xr_sprintf(str, "%s" DELIMITER "%s", path2, fn.c_str());
    return Load(path_alias, str, fatal);
}

// Load and parse xml file
bool XMLDocument::Load(pcstr path, pcstr xml_filename, bool fatal)
{
    IReader* F = FS.r_open(path, xml_filename);
    if (!F)
    {
        R_ASSERT3(!fatal, "Can't find specified xml file", xml_filename);
        return false;
    }

    xr_strcpy(m_xml_file_name, xml_filename);

    Composer text{ *this, path, fatal };
    text.Add(*F);
    FS.r_close(F);

    if (!Set(text.Text(), fatal))
        return false;

    LayMods(path, xml_filename);
    // XMS module DOM patches ride on the parsed document
    XMS::ApplyXmlPatches(*this, xml_filename);
    return true;
}

void XMLDocument::LayMods(pcstr path, pcstr xml_filename)
{
    using Source = CLocatorAPI::Source;
    using XmlLayers::Kind;
    const auto versions_of = [path](pcstr name)
    {
        string_path full;
        if (!path || !path[0])
            return FS.versions(name);
        FS.update_path(full, path, name);
        return FS.versions(full);
    };
    const auto of_game = [](const CLocatorAPI::file& version) { return FS.source_of(version) == Source::Game; };
    const auto of_mod = [](const CLocatorAPI::file& version)
    {
        const Source source = FS.source_of(version);
        return source == Source::Mod || source == Source::Disk;
    };

    xr_vector<CLocatorAPI::file> versions = versions_of(xml_filename);
    if (versions.empty() || of_game(versions.back()))
        return;

    // Ours is on the top, or a mod's file covers it.
    std::shared_ptr<XmlTree> ours;
    size_t port = CLocatorAPI::ON_DISK;
    if (XmlLayers::kind_of(*m_tree) != Kind::Plain)
        ours = m_tree;
    for (auto version = versions.rbegin(); version != versions.rend(); ++version)
    {
        if (FS.source_of(*version) != Source::Port)
            continue;
        port = version->vfs;
        if (!ours)
            ours = read_version(*this, path, *version);
        break;
    }
    if (!ours || XmlLayers::kind_of(*ours) == Kind::Plain)
        return;
    if (ours == m_tree)
        versions.pop_back();

    // The game had one layout for both formats, and that is the one a mod has changed.
    constexpr std::string_view wide = "_16.xml";
    if (xr_string plain = xml_filename; plain.ends_with(wide) && std::ranges::none_of(versions, of_game))
    {
        plain.replace(plain.size() - wide.size(), wide.size(), ".xml");
        // Who has made both means the wide one here.
        const auto has_wide = [&, made = versions.size()](const CLocatorAPI::file& version)
        {
            return of_mod(version) && std::ranges::any_of(std::span(versions).first(made),
                [&](const CLocatorAPI::file& own) { return of_mod(own) && own.vfs == version.vfs; });
        };
        for (const CLocatorAPI::file& version : versions_of(plain.c_str()))
            if (!has_wide(version))
                versions.push_back(version);
        std::ranges::stable_sort(versions, {}, [](const CLocatorAPI::file& version) { return version.vfs; });
    }

    // Places a mod gave to what it added to a form are places in the game's form, which is not ours.
    bool with_script = false;
    if (const pcstr script = XmlLayers::script_of(*ours))
    {
        string_path full;
        FS.update_path(full, "$game_scripts$", (xr_string(script) + ".script").c_str());
        with_script = ModScript::is_read(full);
    }

    // A mod that made its form for the wide screen alone has that one for any.
    if (xr_string name = xml_filename; with_script && name.ends_with(".xml") && !name.ends_with(wide) && std::ranges::none_of(versions, of_mod))
    {
        name.replace(name.size() - xr_strlen(".xml"), xr_strlen(".xml"), wide);
        std::ranges::copy_if(versions_of(name.c_str()), std::back_inserter(versions), of_mod);
    }

    const auto game = std::ranges::find_last_if(versions, of_game);
    if (game.empty())
        return;
    if (std::ranges::none_of(versions, of_mod))
    {
        // The script of a mod over our layout may ask for what only the game's has.
        if (with_script)
            m_tree->beneath = read_version(*this, path, game.front());
        return;
    }

    const std::shared_ptr<const XmlTree> own = ours;
    std::shared_ptr<XmlTree> was;
    bool replaced = false;
    for (const CLocatorAPI::file& version : versions)
    {
        const Source source = FS.source_of(version);
        const bool untouched = source == Source::Mod && version.crc == game.front().crc;
        if (!of_mod(version) || untouched)
            continue;
        const std::shared_ptr<XmlTree> theirs = read_version(*this, path, version);
        if (!theirs->Root() || XmlLayers::kind_of(*theirs) != Kind::Plain)
            continue;
        if (!was)
            was = read_version(*this, path, game.front());

        auto laid = std::make_shared<XmlTree>();
        laid->CopyFrom(*ours);
        const bool later = source == Source::Disk || (port != CLocatorAPI::ON_DISK && version.vfs > port);
        replaced = replaced || with_script || !XmlLayers::lay(*laid, *was, *theirs, later);
        ours = replaced ? theirs : std::move(laid);
        Msg("* [%s]: a mod's layout %s", xml_filename, replaced ? "is in its place" : "lies over it");
    }
    m_tree = std::move(ours);
    if (m_tree != own)
        m_tree->beneath = own;
    m_root = m_tree->Root();
}

bool XMLDocument::Demand(pcstr path, const size_t index)
{
    return NavigateToNode(path, index) ||
        (!index && !GetLocalRoot() && XmlLayers::take(*m_tree, path) && NavigateToNode(path));
}

bool XMLDocument::Set(pcstr text, bool fatal)
{
    R_ASSERT(text != nullptr);
    ClearInternal();
    m_tree = std::make_shared<XmlTree>();
    if (!m_tree->Parse(text))
    {
        const bool canSkipError = IgnoringMissingEndTagError() && m_tree->Error() == XmlError::EndTag;
        R_ASSERT3(!fatal || canSkipError, m_tree->ErrorText(), m_xml_file_name);
        if (!canSkipError)
            return false;
    }

    m_root = m_tree->Root();
    return true;
}

XML_NODE XMLDocument::NavigateToNode(CONST_XML_NODE start_node, pcstr path, const size_t node_index) const
{
    R_ASSERT3(start_node && path, "NavigateToNode failed in XML file ", m_xml_file_name);

    // The index is of the first name alone: below it a path takes the first node of each.
    std::string_view rest{ path };
    size_t skip = node_index;
    XML_NODE node = nullptr;
    for (CONST_XML_NODE parent = start_node; parent && !rest.empty(); parent = node)
    {
        const size_t end = rest.find(':');
        const std::string_view name = rest.substr(0, end);
        rest = end == rest.npos ? std::string_view{} : rest.substr(end + 1);

        node = parent->FirstChild(name);
        for (; node && skip; --skip)
            node = node->NextSibling(name);
        skip = 0;
    }
    return node;
}

XML_NODE XMLDocument::NavigateToNode(pcstr path, const size_t node_index) const
{
    return NavigateToNode(GetLocalRoot() ? GetLocalRoot() : GetRoot(), path, node_index);
}

pcstr XMLDocument::Read(pcstr path, const size_t index, pcstr default_str_val) const
{
    CONST_XML_NODE node = NavigateToNode(path, index);
    pcstr result = Read(node, default_str_val);
    return result;
}

pcstr XMLDocument::Read(CONST_XML_NODE start_node, pcstr path, const size_t index, pcstr default_str_val) const
{
    CONST_XML_NODE node = NavigateToNode(start_node, path, index);
    pcstr result = Read(node, default_str_val);
    return result;
}

pcstr XMLDocument::Read(CONST_XML_NODE node, pcstr default_str_val) const
{
    if (!node)
        return default_str_val;

    node = node->FirstChild();
    return node && node->GetKind() == XmlNode::Kind::Text ? node->Value() : default_str_val;
}

int XMLDocument::ReadInt(pcstr path, const size_t index, const int default_int_val) const
{
    pcstr result_str = Read(path, index, nullptr);
    if (result_str == nullptr)
        return default_int_val;

    return atoi(result_str);
}

int XMLDocument::ReadInt(CONST_XML_NODE start_node, pcstr path, const size_t index, const int default_int_val) const
{
    pcstr result_str = Read(start_node, path, index, nullptr);
    if (result_str == nullptr)
        return default_int_val;

    return atoi(result_str);
}

float XMLDocument::ReadFlt(pcstr path, const size_t index, float default_flt_val) const
{
    pcstr result_str = Read(path, index, nullptr);
    if (result_str == nullptr)
        return default_flt_val;

    return static_cast<float>(atof(result_str));
}

float XMLDocument::ReadFlt(CONST_XML_NODE start_node, pcstr path, const size_t index, float default_flt_val) const
{
    pcstr result_str = Read(start_node, path, index, nullptr);
    if (result_str == nullptr)
        return default_flt_val;

    return static_cast<float>(atof(result_str));
}

pcstr XMLDocument::ReadAttrib(CONST_XML_NODE start_node, pcstr path, const size_t index, pcstr attrib, pcstr default_str_val) const
{
    CONST_XML_NODE node = NavigateToNode(start_node, path, index);
    return ReadAttrib(node, attrib, default_str_val);
}

pcstr XMLDocument::ReadAttrib(pcstr path, const size_t index, pcstr attrib, pcstr default_str_val) const
{
    CONST_XML_NODE node = NavigateToNode(path, index);
    return ReadAttrib(node, attrib, default_str_val);
}

pcstr XMLDocument::ReadAttrib(CONST_XML_NODE node, pcstr attrib, pcstr default_str_val) const
{
    const pcstr result = node ? node->Attribute(attrib) : nullptr;
    return result ? result : default_str_val;
}

int XMLDocument::ReadAttribInt(CONST_XML_NODE node, pcstr attrib, const int default_int_val) const
{
    pcstr result_str = ReadAttrib(node, attrib, nullptr);

    if (result_str == nullptr)
        return default_int_val;

    return atoi(result_str);
}

int XMLDocument::ReadAttribInt(pcstr path, const size_t index, pcstr attrib, int default_int_val) const
{
    pcstr result_str = ReadAttrib(path, index, attrib, nullptr);

    if (result_str == nullptr)
        return default_int_val;

    return atoi(result_str);
}

float XMLDocument::ReadAttribFlt(pcstr path, const size_t index, pcstr attrib, const float default_flt_val) const
{
    pcstr result_str = ReadAttrib(path, index, attrib, nullptr);

    if (result_str == nullptr)
        return default_flt_val;

    return static_cast<float>(atof(result_str));
}

float XMLDocument::ReadAttribFlt(CONST_XML_NODE node, pcstr attrib, const float default_flt_val) const
{
    pcstr result_str = ReadAttrib(node, attrib, nullptr);

    if (result_str == nullptr)
        return default_flt_val;

    return static_cast<float>(atof(result_str));
}

int XMLDocument::GetNodesNum(pcstr path, const size_t index, pcstr tag_name) const
{
    CONST_XML_NODE node;
    CONST_XML_NODE root = GetLocalRoot() ? GetLocalRoot() : GetRoot();

    if (path != nullptr)
    {
        node = NavigateToNode(path, index);

        if (!node)
            node = root;
    }
    else
        node = root;

    if (!node)
        return 0;

    return GetNodesNum(node, tag_name);
}

int XMLDocument::GetNodesNum(CONST_XML_NODE node, pcstr tag_name, bool includingComments /*= true*/) const
{
    if (!node)
        return 0;

    CONST_XML_NODE el;

    if (!tag_name)
        el = node->FirstChild();
    else
        el = node->FirstChild(tag_name);

    int result = 0;

    while (el)
    {
        if (includingComments || el->GetKind() != XmlNode::Kind::Comment)
            ++result;
        if (!tag_name)
            el = el->NextSibling();
        else
            el = el->NextSibling(tag_name);
    }

    return result;
}

#include "stdafx.h"

#include "XMLDocument.hpp"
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

    // XMS module DOM patches ride on the parsed document
    XMS::ApplyXmlPatches(*this, xml_filename);
    return true;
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

XML_NODE XMLDocument::NavigateToNodeWithAttribute(pcstr tag_name, pcstr attrib_name, pcstr attrib_value) const
{
    const XML_NODE root = GetLocalRoot() ? GetLocalRoot() : GetRoot();
    for (XML_NODE node = root ? root->FirstChild(tag_name) : nullptr; node; node = node->NextSibling(tag_name))
        if (0 == xr_strcmp(ReadAttrib(node, attrib_name, ""), attrib_value))
            return node;
    return nullptr;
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

int XMLDocument::ReadInt(CONST_XML_NODE node, const int default_int_val) const
{
    pcstr result_str = Read(node, nullptr);

    if (result_str == nullptr)
        return default_int_val;

    return atoi(result_str);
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

float XMLDocument::ReadFlt(CONST_XML_NODE node, float default_flt_val) const
{
    pcstr result_str = Read(node, nullptr);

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

int XMLDocument::ReadAttribInt(CONST_XML_NODE start_node, pcstr path, const size_t index, pcstr attrib, const int default_int_val) const
{
    pcstr result_str = ReadAttrib(start_node, path, index, attrib, nullptr);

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

float XMLDocument::ReadAttribFlt(CONST_XML_NODE start_node, pcstr path, const size_t index, pcstr attrib, const float default_flt_val) const
{
    pcstr result_str = ReadAttrib(start_node, path, index, attrib, nullptr);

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

size_t XMLDocument::GetNodesNum(pcstr path, const size_t index, pcstr tag_name) const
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

size_t XMLDocument::GetNodesNum(CONST_XML_NODE node, pcstr tag_name, bool includingComments /*= true*/) const
{
    if (!node)
        return 0;

    CONST_XML_NODE el;

    if (!tag_name)
        el = node->FirstChild();
    else
        el = node->FirstChild(tag_name);

    size_t result = 0;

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

//нахождение элемента по его атрибуту
XML_NODE XMLDocument::SearchForAttribute(
    pcstr path, const size_t index, pcstr tag_name, pcstr attrib, pcstr attrib_value_pattern) const
{
    CONST_XML_NODE start_node = NavigateToNode(path, index);
    return SearchForAttribute(start_node, tag_name, attrib, attrib_value_pattern);;
}

XML_NODE XMLDocument::SearchForAttribute(
    CONST_XML_NODE start_node, pcstr tag_name, pcstr attrib, pcstr attrib_value_pattern) const
{
    while (start_node)
    {
        const pcstr value = start_node->Attribute(attrib);
        if (value && 0 == xr_strcmp(value, attrib_value_pattern) && 0 == xr_strcmp(start_node->Value(), tag_name))
            return const_cast<XML_NODE>(start_node);

        CONST_XML_NODE newEl = start_node->FirstChild(tag_name);
        newEl = SearchForAttribute(newEl, tag_name, attrib, attrib_value_pattern);
        if (newEl)
            return const_cast<XML_NODE>(newEl);

        start_node = start_node->NextSibling(tag_name);
    }

    return nullptr;
}

pcstr XMLDocument::CheckUniqueAttrib(CONST_XML_NODE start_node, pcstr tag_name, pcstr attrib_name)
{
    m_AttribValues.clear();
    for (CONST_XML_NODE node = start_node ? start_node->FirstChild(tag_name) : nullptr; node;
         node = node->NextSibling(tag_name))
    {
        const pcstr value = ReadAttrib(node, attrib_name, nullptr);
        if (std::ranges::contains(m_AttribValues, shared_str{ value }))
            return value;
        m_AttribValues.emplace_back(value);
    }

    m_AttribValues.clear();
    return nullptr;
}

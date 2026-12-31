// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "XmlTree.h"

#include <array>

namespace
{
enum : u8
{
    Space = 1 << 0,
    NameStart = 1 << 1,
    NameChar = 1 << 2,
    Special = 1 << 3, // ends a run of a text's plain characters
};

// Bytes past ASCII are letters: the reader does not know the file's code page.
constexpr std::array<u8, 256> Classes = []
{
    std::array<u8, 256> classes{};
    for (const char space : { ' ', '\t', '\n', '\v', '\f', '\r' })
        classes[u8(space)] = Space | Special;
    for (int c = 'a'; c <= 'z'; ++c)
        classes[c] = classes[c - 'a' + 'A'] = NameStart | NameChar;
    for (int c = '0'; c <= '9'; ++c)
        classes[c] = NameChar;
    for (int c = 127; c < 256; ++c)
        classes[c] = NameStart | NameChar;
    classes['_'] = NameStart | NameChar;
    classes['&'] = classes['\0'] = Special;
    for (const char mark : { '-', '.', ':' })
        classes[u8(mark)] = NameChar;
    return classes;
}();

constexpr bool Has(const char c, const u8 what) { return Classes[u8(c)] & what; }

constexpr int Utf8Length(const u8 lead)
{
    if (lead < 0xc2 || lead > 0xf4)
        return 1;
    return lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
}

struct Entity
{
    std::string_view name;
    char value;
};

constexpr Entity Entities[] = { { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&apos;", '\'' } };
} // namespace

pcstr XmlNode::Attribute(pcstr name) const
{
    for (const XmlAttribute* attribute = m_attributes; attribute; attribute = attribute->next)
        if (0 == strcmp(attribute->name, name))
            return attribute->value;
    return nullptr;
}

XmlNode* XmlNode::Find(XmlNode* node, std::string_view value)
{
    while (node && !node->Is(value))
        node = node->m_next;
    return node;
}

XmlNode* XmlNode::FindElement(XmlNode* node, std::string_view tag)
{
    while (node && (node->m_kind != Kind::Element || (tag.data() && !node->Is(tag))))
        node = node->m_next;
    return node;
}

// Every step answers false once nothing more can be read; the first error is the one that is told.
class XmlTree::Reader
{
public:
    Reader(XmlTree& tree, pcstr text) : m_tree(tree), m_at(text) {}

    void ReadDocument()
    {
        if (!*m_at)
            return (void)Fail(XmlError::Empty);
        if (StartsWith("\xef\xbb\xbf"))
        {
            m_encoding = Encoding::Utf8;
            m_tree.m_encoding = "utf-8";
        }

        for (bool more = SkipSpace(); more && *m_at == '<';)
        {
            XmlNode* node = Identify();
            more = ReadNode(*node);
            Link(m_tree.m_document, *node);
            more = more && SkipSpace();
        }
        if (!m_tree.m_document.m_first)
            Fail(XmlError::Empty);
    }

private:
    enum class Encoding : u8
    {
        Unknown,
        Utf8,
        Bytes,
    };

    bool Fail(const XmlError error)
    {
        if (m_tree.m_error == XmlError::None)
            m_tree.m_error = error;
        return false;
    }

    bool StartsWith(std::string_view what) const { return 0 == strncmp(m_at, what.data(), what.size()); }
    bool StartsWithNoCase(std::string_view what) const { return 0 == xr_strnicmp(m_at, what.data(), what.size()); }

    bool SkipSpace()
    {
        if (!*m_at)
            return false;
        for (;;)
        {
            while (Has(*m_at, Space))
                ++m_at;
            // A byte order mark counts for nothing wherever it stands.
            if (m_encoding == Encoding::Utf8 && u8(*m_at) == 0xef
                && (StartsWith("\xef\xbb\xbf") || StartsWith("\xef\xbf\xbe") || StartsWith("\xef\xbf\xbf")))
                m_at += 3;
            else
                return true;
        }
    }

    std::string_view ReadName()
    {
        const pcstr start = m_at;
        if (Has(*m_at, NameStart))
            while (Has(*m_at, NameChar))
                ++m_at;
        return { start, size_t(m_at - start) };
    }

    XmlNode* Identify() const
    {
        XmlNode* node = m_tree.Make<XmlNode>();
        if (StartsWithNoCase("<?xml"))
            node->m_kind = XmlNode::Kind::Declaration;
        else if (StartsWith("<!--"))
            node->m_kind = XmlNode::Kind::Comment;
        else if (StartsWith("<![CDATA["))
            node->m_kind = XmlNode::Kind::Text;
        else if (Has(m_at[1], NameStart))
            node->m_kind = XmlNode::Kind::Element;
        else
            node->m_kind = XmlNode::Kind::Unknown;
        return node;
    }

    bool ReadNode(XmlNode& node)
    {
        switch (node.m_kind)
        {
        case XmlNode::Kind::Element: return ReadElement(node);
        case XmlNode::Kind::Declaration: return ReadDeclaration();
        case XmlNode::Kind::Comment: return ReadRaw(node, "<!--", "-->");
        case XmlNode::Kind::Text: return ReadRaw(node, "<![CDATA[", "]]>");
        default: return ReadRaw(node, "<", ">");
        }
    }

    bool ReadRaw(XmlNode& node, std::string_view open, std::string_view close)
    {
        const pcstr start = m_at + open.size();
        const pcstr end = strstr(start, close.data());
        const size_t length = end ? end - start : strlen(start);
        m_tree.SetValue(node, { start, length });
        m_at = start + length + (end ? close.size() : 0);
        return true;
    }

    bool ReadElement(XmlNode& element)
    {
        ++m_at;
        const std::string_view tag = ReadName();
        if (tag.empty() || !*m_at)
            return Fail(XmlError::ElementName);
        m_tree.SetValue(element, tag);

        for (;;)
        {
            SkipSpace();
            switch (*m_at)
            {
            case '\0': return Fail(XmlError::Attributes);
            case '/':
                if (*++m_at != '>')
                    return Fail(XmlError::EmptyTag);
                ++m_at;
                return true;
            case '>':
                ++m_at;
                if (!ReadChildren(element) || !StartsWith("</") || 0 != strncmp(m_at + 2, tag.data(), tag.size())
                    || m_at[2 + tag.size()] != '>')
                    return Fail(XmlError::EndTag);
                m_at += tag.size() + 3;
                return true;
            }

            std::string_view name;
            if (!ReadAttribute(name) || !*m_at)
                return Fail(XmlError::Element);
            XmlAttribute*& attribute = *FindAttribute(element, name);
            if (attribute)
            {
                // Two attributes of one name: the later value stays, and the element ends the reading.
                attribute->value = m_tree.Keep(m_text);
                return false;
            }
            attribute = m_tree.Make<XmlAttribute>();
            attribute->name = m_tree.Keep(name);
            attribute->value = m_tree.Keep(m_text);
        }
    }

    bool ReadChildren(XmlNode& element)
    {
        bool more = SkipSpace();
        while (more && *m_at)
        {
            if (*m_at != '<')
            {
                more = ReadText('<', true);
                if (!std::ranges::all_of(m_text, [](const char c) { return Has(c, Space); }))
                {
                    XmlNode* text = m_tree.Make<XmlNode>();
                    text->m_kind = XmlNode::Kind::Text;
                    m_tree.SetValue(*text, m_text);
                    Link(element, *text);
                }
            }
            else if (m_at[1] == '/')
                return true;
            else
            {
                XmlNode* node = Identify();
                more = ReadNode(*node);
                Link(element, *node);
            }
            more = more && SkipSpace();
        }
        return more || Fail(XmlError::ElementValue);
    }

    // Leaves the value in m_text.
    bool ReadAttribute(std::string_view& name)
    {
        name = ReadName();
        if (name.empty() || !*m_at)
            return Fail(XmlError::Attributes);
        SkipSpace();
        if (*m_at != '=')
            return Fail(XmlError::Attributes);
        ++m_at;
        SkipSpace();
        if (!*m_at)
            return Fail(XmlError::Attributes);

        if (const char quote = *m_at; quote == '\'' || quote == '"')
        {
            ++m_at;
            if (!ReadText(quote, false))
                return false;
            if (*m_at)
                ++m_at;
            return true;
        }

        m_text.clear();
        for (; *m_at && !Has(*m_at, Space) && *m_at != '/' && *m_at != '>'; ++m_at)
        {
            if (*m_at == '\'' || *m_at == '"')
                return Fail(XmlError::Attributes);
            m_text += *m_at;
        }
        return true;
    }

    // Up to the end character, which it does not take.
    bool ReadText(const char end, const bool condense)
    {
        m_text.clear();
        if (condense)
            SkipSpace();
        const bool utf8 = m_encoding == Encoding::Utf8;
        const auto is_plain = [=](const char c)
        {
            return c != end && !Has(c, Special) && !(utf8 && Utf8Length(c) > 1);
        };
        bool blank = false;
        while (*m_at && *m_at != end)
        {
            if (condense && Has(*m_at, Space))
            {
                blank = true;
                ++m_at;
                continue;
            }
            if (blank)
            {
                m_text += ' ';
                blank = false;
            }

            if (const pcstr start = m_at; is_plain(*m_at))
            {
                while (is_plain(*m_at))
                    ++m_at;
                m_text.append(start, m_at);
            }
            else if (*m_at == '&')
            {
                if (!ReadEntity())
                    return false;
            }
            else
                for (int length = utf8 ? Utf8Length(*m_at) : 1; length && *m_at; --length)
                    m_text += *m_at++;
        }
        return true;
    }

    bool ReadEntity()
    {
        if (m_at[1] == '#' && m_at[2])
        {
            const u32 base = m_at[2] == 'x' ? 16 : 10;
            pcstr digit = m_at + (base == 16 ? 3 : 2);
            const pcstr end = strchr(digit, ';');
            if (!end)
                return false;
            u32 code = 0;
            for (; digit != end; ++digit)
            {
                const char c = *digit;
                u32 value = base;
                if (c >= '0' && c <= '9')
                    value = c - '0';
                else if (c >= 'a' && c <= 'f')
                    value = c - 'a' + 10;
                else if (c >= 'A' && c <= 'F')
                    value = c - 'A' + 10;
                if (value >= base)
                    return false;
                code = code * base + value;
            }
            m_at = end + 1;
            AppendCode(code);
            return true;
        }

        for (const Entity& entity : Entities)
            if (StartsWith(entity.name))
            {
                m_text += entity.value;
                m_at += entity.name.size();
                return true;
            }
        ++m_at;
        return true;
    }

    void AppendCode(const u32 code)
    {
        const auto tail = [code](const u32 shift) { return char(0x80 | ((code >> shift) & 0x3f)); };
        if (m_encoding != Encoding::Utf8 || code < 0x80)
            m_text += char(code);
        else if (code < 0x800)
            m_text += { char(0xc0 | (code >> 6)), tail(0) };
        else if (code < 0x10000)
            m_text += { char(0xe0 | (code >> 12)), tail(6), tail(0) };
        else if (code < 0x200000)
            m_text += { char(0xf0 | (code >> 18)), tail(12), tail(6), tail(0) };
    }

    // It is read for the encoding alone. One that names none means UTF-8.
    bool ReadDeclaration()
    {
        m_at += 5;
        xr_string encoding;
        bool closed = false;
        while (*m_at && !closed)
        {
            SkipSpace();
            const bool names_encoding = StartsWithNoCase("encoding");
            if (*m_at == '>')
            {
                ++m_at;
                closed = true;
            }
            else if (names_encoding || StartsWithNoCase("version") || StartsWithNoCase("standalone"))
            {
                std::string_view name;
                if (!ReadAttribute(name))
                    break;
                if (names_encoding)
                    encoding = m_text;
            }
            else
                while (*m_at && *m_at != '>' && !Has(*m_at, Space))
                    ++m_at;
        }

        if (m_encoding == Encoding::Unknown)
        {
            const bool utf8 = encoding.empty() || 0 == xr_strnicmp(encoding.c_str(), "utf-8", 5)
                || 0 == xr_strnicmp(encoding.c_str(), "utf8", 4);
            m_encoding = utf8 ? Encoding::Utf8 : Encoding::Bytes;
            m_tree.m_encoding = m_tree.Keep(encoding);
        }
        return closed;
    }

    XmlTree& m_tree;
    pcstr m_at;
    Encoding m_encoding{ Encoding::Unknown };
    xr_string m_text;
};

bool XmlTree::Parse(pcstr text)
{
    Clear();
    Reader{ *this, text }.ReadDocument();
    return m_error == XmlError::None;
}

void XmlTree::CopyFrom(const XmlTree& source)
{
    Clear();
    for (const XmlNode* child = source.m_document.FirstChild(); child; child = child->NextSibling())
        Append(m_document, *child);
    m_encoding = Keep(source.m_encoding);
    m_error = source.m_error;
    beneath = source.beneath;
}

void XmlTree::Clear()
{
    m_document = {};
    m_encoding = "";
    m_error = XmlError::None;
    m_arena.release();
    beneath.reset();
}

pcstr XmlTree::ErrorText() const
{
    switch (m_error)
    {
    case XmlError::None: return "No error";
    case XmlError::Element: return "Error parsing Element.";
    case XmlError::ElementName: return "Failed to read Element name";
    case XmlError::ElementValue: return "Error reading Element value.";
    case XmlError::Attributes: return "Error reading Attributes.";
    case XmlError::EmptyTag: return "Error: empty tag.";
    case XmlError::EndTag: return "Error reading end tag.";
    case XmlError::Empty: return "Error document empty.";
    }
    NODEFAULT;
}

pcstr XmlTree::Keep(std::string_view text)
{
    const auto copy = static_cast<char*>(m_arena.allocate(text.size() + 1, 1));
    memcpy(copy, text.data(), text.size());
    copy[text.size()] = '\0';
    return copy;
}

void XmlTree::SetValue(XmlNode& node, std::string_view value)
{
    node.m_value = Keep(value);
    node.m_length = u32(strlen(node.m_value));
}

void XmlTree::Link(XmlNode& parent, XmlNode& child)
{
    child.m_parent = &parent;
    (parent.m_last ? parent.m_last->m_next : parent.m_first) = &child;
    parent.m_last = &child;
}

XmlAttribute** XmlTree::FindAttribute(XmlNode& element, std::string_view name)
{
    XmlAttribute** place = &element.m_attributes;
    while (*place && name != (*place)->name)
        place = &(*place)->next;
    return place;
}

XmlNode* XmlTree::Copy(const XmlNode& source)
{
    switch (source.m_kind)
    {
    case XmlNode::Kind::Element:
    case XmlNode::Kind::Text:
    case XmlNode::Kind::Comment: break;
    default: return nullptr;
    }

    XmlNode* copy = Make<XmlNode>();
    copy->m_kind = source.m_kind;
    SetValue(*copy, source.m_value);
    XmlAttribute** place = &copy->m_attributes;
    for (const XmlAttribute* from = source.m_attributes; from; from = from->next, place = &(*place)->next)
    {
        *place = Make<XmlAttribute>();
        (*place)->name = Keep(from->name);
        (*place)->value = Keep(from->value);
    }
    for (const XmlNode* child = source.m_first; child; child = child->m_next)
        if (XmlNode* child_copy = Copy(*child))
            Link(*copy, *child_copy);
    return copy;
}

XmlNode* XmlTree::Append(XmlNode& parent, const XmlNode& source)
{
    XmlNode* copy = Copy(source);
    if (copy)
        Link(parent, *copy);
    return copy;
}

XmlNode* XmlTree::InsertBefore(XmlNode& next, const XmlNode& source)
{
    XmlNode* copy = Copy(source);
    if (!copy)
        return nullptr;
    copy->m_parent = next.m_parent;
    copy->m_next = &next;
    XmlNode** place = &next.m_parent->m_first;
    while (*place != &next)
        place = &(*place)->m_next;
    *place = copy;
    return copy;
}

void XmlTree::SetAttribute(XmlNode& element, pcstr name, pcstr value)
{
    XmlAttribute*& attribute = *FindAttribute(element, name);
    if (!attribute)
    {
        attribute = Make<XmlAttribute>();
        attribute->name = Keep(name);
    }
    attribute->value = Keep(value);
}

void XmlTree::RemoveAttribute(XmlNode& element, pcstr name)
{
    if (XmlAttribute*& attribute = *FindAttribute(element, name); attribute)
        attribute = attribute->next;
}

void XmlTree::Remove(XmlNode& node)
{
    XmlNode& parent = *node.m_parent;
    XmlNode* previous = nullptr;
    for (XmlNode* child = parent.m_first; child != &node; child = child->m_next)
        previous = child;
    (previous ? previous->m_next : parent.m_first) = node.m_next;
    if (parent.m_last == &node)
        parent.m_last = previous;
    node.m_parent = node.m_next = nullptr;
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_string.h"

#include <memory>
#include <memory_resource>
#include <string_view>

struct XmlAttribute
{
    pcstr name;
    pcstr value;
    XmlAttribute* next;
};

class XmlNode
{
public:
    enum class Kind : u8
    {
        Document,
        Element,
        Text,
        Comment,
        Unknown,
        Declaration,
    };

    Kind GetKind() const { return m_kind; }

    // An element's tag, or the text of what is no element.
    pcstr Value() const { return m_value; }

    XmlNode* Parent() const { return m_parent; }
    XmlNode* FirstChild() const { return m_first; }
    XmlNode* NextSibling() const { return m_next; }

    // The first child, or the first of what follows, whose value this is.
    XmlNode* FirstChild(std::string_view value) const { return Find(m_first, value); }
    XmlNode* NextSibling(std::string_view value) const { return Find(m_next, value); }

    // The same among the elements alone; no tag is any.
    XmlNode* FirstElement(std::string_view tag = {}) const { return FindElement(m_first, tag); }
    XmlNode* NextElement(std::string_view tag = {}) const { return FindElement(m_next, tag); }

    // Null when there is none of this name.
    pcstr Attribute(pcstr name) const;
    const XmlAttribute* Attributes() const { return m_attributes; }

private:
    friend class XmlTree;

    bool Is(std::string_view value) const { return std::string_view{ m_value, m_length } == value; }
    static XmlNode* Find(XmlNode* node, std::string_view value);
    static XmlNode* FindElement(XmlNode* node, std::string_view tag);

    pcstr m_value{ "" };
    u32 m_length{};
    Kind m_kind{ Kind::Document };
    XmlAttribute* m_attributes{};
    XmlNode* m_parent{};
    XmlNode* m_first{};
    XmlNode* m_last{};
    XmlNode* m_next{};
};

enum class XmlError : u8
{
    None,
    Element,
    ElementName,
    ElementValue,
    Attributes,
    EmptyTag,
    EndTag,
    Empty,
};

// An XML file as a tree. The reader forgives what the game's files and the mods over them do: names are bytes of
// whatever code page the file is in, an entity nobody knows is dropped, a value needs no quotes, the blanks between
// two words are one space. A file that breaks keeps what was read of it.
// Everything of a tree lies in its own arena and goes with it.
class XmlTree
{
public:
    XmlTree() = default;
    XmlTree(const XmlTree&) = delete;
    XmlTree& operator=(const XmlTree&) = delete;

    bool Parse(pcstr text);
    // Becomes a copy of another tree: its elements, texts and comments.
    void CopyFrom(const XmlTree& source);
    void Clear();

    // As the declaration names it, "utf-8" for a file with a byte order mark; empty: the file names none.
    pcstr Encoding() const { return m_encoding; }

    XmlError Error() const { return m_error; }
    pcstr ErrorText() const;

    XmlNode* Root() const { return m_document.FirstElement(); }
    const XmlNode& Document() const { return m_document; }

    // Edits. A copy may come from another tree; what is no element, text or comment is not copied.
    XmlNode* Append(XmlNode& parent, const XmlNode& source);
    XmlNode* InsertBefore(XmlNode& next, const XmlNode& source);
    void SetAttribute(XmlNode& element, pcstr name, pcstr value);
    void RemoveAttribute(XmlNode& element, pcstr name);
    void Remove(XmlNode& node);

    // The version of the same file this one stands over, for what is asked of it and is not here (XmlLayers.h).
    std::shared_ptr<const XmlTree> beneath;

private:
    class Reader;

    template <typename T>
    T* Make() { return new (m_arena.allocate(sizeof(T), alignof(T))) T{}; }

    pcstr Keep(std::string_view text);
    void SetValue(XmlNode& node, std::string_view value);
    XmlNode* Copy(const XmlNode& source);
    static void Link(XmlNode& parent, XmlNode& child);
    static XmlAttribute** FindAttribute(XmlNode& element, std::string_view name);

    std::pmr::monotonic_buffer_resource m_arena{ 4096 };
    XmlNode m_document;
    pcstr m_encoding{ "" };
    XmlError m_error{ XmlError::None };
};

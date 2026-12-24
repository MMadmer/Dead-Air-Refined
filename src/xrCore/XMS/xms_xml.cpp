// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xms_xml.h"
#include "xms_core.h"
#include "xrCore/XML/XMLDocument.hpp"

#include <io.h>

#include "xrCommon/xr_unordered_map.h"
#include "xrCommon/xr_string.h"

namespace XMS
{
namespace
{
struct PatchRef
{
    xr_string module_id;
    u16 layer{0};
    XmlNode* patch_root{nullptr}; // <xms-patch> element, owned by doc below
    std::shared_ptr<XmlTree> doc;
};

struct XmlState
{
    bool built{false};
    xr_unordered_map<xr_string, xr_vector<PatchRef>> by_target;
    // last module that touched a node, for ledger attribution
    xr_unordered_map<xr_string, xr_string> last_toucher;
};

XmlState& xs()
{
    static XmlState state;
    return state;
}

xr_string normalize_target(pcstr name)
{
    xr_string result(name ? name : "");
    for (char& c : result)
    {
        if (c == '/')
            c = '\\';
        else
            c = char(tolower(u8(c)));
    }
    return result;
}

void collect_xmlp(pcstr dir, xr_vector<xr_string>& out)
{
    string_path pattern;
    strconcat(pattern, dir, "*");
    _finddata_t entry;
    const intptr_t handle = _findfirst(pattern, &entry);
    if (handle == -1)
        return;
    do
    {
        if (0 == xr_strcmp(entry.name, ".") || 0 == xr_strcmp(entry.name, ".."))
            continue;
        string_path full;
        strconcat(full, dir, entry.name);
        if (entry.attrib & _A_SUBDIR)
        {
            xr_strcat(full, DELIMITER);
            collect_xmlp(full, out);
            continue;
        }
        const size_t len = xr_strlen(entry.name);
        if (len > 5 && 0 == _stricmp(entry.name + len - 5, ".xmlp"))
            out.emplace_back(full);
    } while (_findnext(handle, &entry) == 0);
    _findclose(handle);
    std::sort(out.begin(), out.end());
}

void index_patch_file(XmlState& s, pcstr file, pcstr owner_id, u16 layer)
{
    FILE* f = fopen(file, "rb");
    if (!f)
        return;
    fseek(f, 0, SEEK_END);
    const long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    xr_string text;
    text.resize(size_t(std::max(0l, len)));
    const size_t got = len > 0 ? fread(text.data(), 1, size_t(len), f) : 0;
    fclose(f);
    text.resize(got);
    if (text.empty())
        return;

    auto doc = std::make_shared<XmlTree>();
    if (!doc->Parse(text.c_str()))
    {
        Msg("! XMS: bad xmlp [%s]: %s", file, doc->ErrorText());
        return;
    }
    for (XmlNode* patch = doc->Document().FirstElement("xms-patch"); patch; patch = patch->NextElement("xms-patch"))
    {
        pcstr target = patch->Attribute("target");
        if (!target || !target[0])
        {
            Msg("! XMS: xmlp without target attribute [%s]", file);
            continue;
        }
        PatchRef ref;
        ref.module_id = owner_id;
        ref.layer = layer;
        ref.patch_root = patch;
        ref.doc = doc;
        s.by_target[normalize_target(target)].emplace_back(std::move(ref));
    }
}

void build_index()
{
    XmlState& s = xs();
    s.built = true;

    // The BASE layer: the game's own compatibility patches under
    // gamedata\patch\. Same format, applied before any module - this is how
    // the shipped game adjusts a screen it does not own (the UI xml belongs
    // to a third-party mod) without forking the whole file, and modules still
    // patch on top of the result.
    {
        string_path base_dir;
        FS.update_path(base_dir, "$game_data$", "patch" DELIMITER);
        xr_vector<xr_string> files;
        collect_xmlp(base_dir, files);
        for (const xr_string& file : files)
            index_patch_file(s, file.c_str(), "base", 0);
    }

    for (const Module& m : Modules())
    {
        if (m.disabled)
            continue;
        xr_vector<xr_string> files;
        string_path dir;
        strconcat(dir, m.root.c_str(), "patch" DELIMITER);
        collect_xmlp(dir, files);
        for (const xr_string& file : files)
            index_patch_file(s, file.c_str(), m.id.c_str(), m.layer);
    }
    if (!s.by_target.empty())
        Msg("* XMS: xml patch index: %zu target file(s)", s.by_target.size());
}

// path segment: tag, tag#index, tag[attr=value]
XmlNode* find_child(XmlNode* parent, xr_string tag)
{
    int wanted_index = 0;
    xr_string attr_name, attr_value;

    if (const size_t hash = tag.find('#'); hash != xr_string::npos)
    {
        wanted_index = atoi(tag.c_str() + hash + 1);
        tag.resize(hash);
    }
    else if (const size_t bracket = tag.find('['); bracket != xr_string::npos)
    {
        const xr_string spec = tag.substr(bracket + 1, tag.find(']', bracket) - bracket - 1);
        tag.resize(bracket);
        if (const size_t eq = spec.find('='); eq != xr_string::npos)
        {
            attr_name = spec.substr(0, eq);
            attr_value = spec.substr(eq + 1);
        }
    }

    int index = 0;
    for (XmlNode* child = parent->FirstElement(tag.c_str()); child; child = child->NextElement(tag.c_str()))
    {
        if (!attr_name.empty())
        {
            pcstr value = child->Attribute(attr_name.c_str());
            if (!value || attr_value != value)
                continue;
            return child;
        }
        if (index++ == wanted_index)
            return child;
    }
    return nullptr;
}

XmlNode* resolve_path(XmlNode* root, pcstr path)
{
    if (!path || !path[0])
        return root;
    XmlNode* node = root;
    for (pcstr cursor = path; cursor && *cursor && node;)
    {
        pcstr colon = strchr(cursor, ':');
        node = find_child(node, colon ? xr_string(cursor, colon) : xr_string(cursor));
        cursor = colon ? colon + 1 : nullptr;
    }
    return node;
}

void ledger_touch(pcstr target, pcstr node_path, const PatchRef& ref)
{
    XmlState& s = xs();
    xr_string key = xr_string(target) + ":" + (node_path ? node_path : "");
    const auto it = s.last_toucher.find(key);
    AddConflict(ConflictKind::XmlPatch, key.c_str(), it != s.last_toucher.end() ? it->second.c_str() : "base",
        ref.module_id.c_str());
    s.last_toucher[key] = ref.module_id;
}

u32 apply_patch(XMLDocument& doc, pcstr target, const PatchRef& ref)
{
    XmlNode* root = doc.GetRoot();
    if (!root)
        return 0;
    XmlTree& tree = doc.GetTree();
    u32 applied = 0;
    for (XmlNode* op = ref.patch_root->FirstElement(); op; op = op->NextElement())
    {
        pcstr op_name = op->Value();
        if (0 == xr_strcmp(op_name, "append"))
        {
            XmlNode* into = resolve_path(root, op->Attribute("into"));
            if (!into)
            {
                Msg("! XMS: xmlp [%s] append target not found: %s @ %s", ref.module_id.c_str(),
                    op->Attribute("into") ? op->Attribute("into") : "", target);
                continue;
            }
            for (const XmlNode* child = op->FirstChild(); child; child = child->NextSibling())
                tree.Append(*into, *child);
            ledger_touch(target, op->Attribute("into"), ref);
            ++applied;
        }
        else if (0 == xr_strcmp(op_name, "set-attr"))
        {
            XmlNode* node = resolve_path(root, op->Attribute("node"));
            pcstr name = op->Attribute("name");
            pcstr value = op->Attribute("value");
            if (!node || !name || !value)
            {
                Msg("! XMS: xmlp [%s] set-attr failed: %s @ %s", ref.module_id.c_str(),
                    op->Attribute("node") ? op->Attribute("node") : "", target);
                continue;
            }
            tree.SetAttribute(*node, name, value);
            ledger_touch(target, op->Attribute("node"), ref);
            ++applied;
        }
        else if (0 == xr_strcmp(op_name, "replace"))
        {
            XmlNode* node = resolve_path(root, op->Attribute("node"));
            const XmlNode* replacement = op->FirstChild();
            if (!node || node == root || !replacement || !node->Parent())
            {
                Msg("! XMS: xmlp [%s] replace failed: %s @ %s", ref.module_id.c_str(),
                    op->Attribute("node") ? op->Attribute("node") : "", target);
                continue;
            }
            tree.InsertBefore(*node, *replacement);
            tree.Remove(*node);
            ledger_touch(target, op->Attribute("node"), ref);
            ++applied;
        }
        else if (0 == xr_strcmp(op_name, "remove"))
        {
            XmlNode* node = resolve_path(root, op->Attribute("node"));
            if (!node || node == root || !node->Parent())
            {
                Msg("! XMS: xmlp [%s] remove target not found: %s @ %s", ref.module_id.c_str(),
                    op->Attribute("node") ? op->Attribute("node") : "", target);
                continue;
            }
            tree.Remove(*node);
            ledger_touch(target, op->Attribute("node"), ref);
            ++applied;
        }
    }
    return applied;
}
} // namespace

void ApplyXmlPatches(XMLDocument& doc, pcstr xml_filename)
{
    if (!Active())
        return;
    XmlState& s = xs();
    if (!s.built)
        build_index();
    if (s.by_target.empty())
        return;

    const xr_string target = normalize_target(xml_filename);
    const auto it = s.by_target.find(target);
    if (it == s.by_target.end())
        return;

    u32 total = 0;
    for (const PatchRef& ref : it->second)
        total += apply_patch(doc, target.c_str(), ref);
    if (total)
        Msg("* XMS: %u xml patch op(s) applied to [%s]", total, xml_filename);
}

void ApplyXmlPatchText(XMLDocument& doc, pcstr text, pcstr owner_id)
{
    auto parsed = std::make_shared<XmlTree>();
    if (!parsed->Parse(text))
    {
        Msg("! XMS: bad generated patch of [%s]: %s", owner_id, parsed->ErrorText());
        return;
    }
    for (XmlNode* patch = parsed->Document().FirstElement("xms-patch"); patch; patch = patch->NextElement("xms-patch"))
    {
        PatchRef ref;
        ref.module_id = owner_id;
        ref.patch_root = patch;
        ref.doc = parsed;
        pcstr target = patch->Attribute("target");
        apply_patch(doc, normalize_target(target).c_str(), ref);
    }
}
} // namespace XMS

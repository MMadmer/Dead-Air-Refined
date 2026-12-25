// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "base/definitions.h"
#include "xrCore/XMS/xms_core.h"

namespace
{
const XMS::Module* owner_of_definitions(const xr_string& file)
{
    return XMS::FileOwner(CONFIG_PATH, (xr_string("gameplay" DELIMITER) + file).c_str());
}

// An id is one name for the whole game. When a module's file is one side of a duplicate, both owners are said and the
// module's report is to be written again.
bool report_duplicate(pcstr tag, const shared_str& id, const xr_string& kept_file, const xr_string& dropped_file)
{
    const XMS::Module* const kept = XMS::Active() ? owner_of_definitions(kept_file) : nullptr;
    const XMS::Module* const dropped = XMS::Active() ? owner_of_definitions(dropped_file) : nullptr;
    if (!kept && !dropped)
    {
        Msg("! duplicate %s with id[%s] in %s", tag, id.c_str(), dropped_file.c_str());
        return false;
    }

    Msg("! XMS: %s [%s] of %s (%s) is defined again by %s (%s) - the first one keeps the id", tag, id.c_str(),
        XMS::OwnerName(kept), kept_file.c_str(), XMS::OwnerName(dropped), dropped_file.c_str());
    const xr_string subject = xr_string(tag) + " " + id.c_str();
    const xr_string loser = xr_string(XMS::OwnerName(dropped)) + " (" + dropped_file + ")";
    const xr_string winner = xr_string(XMS::OwnerName(kept)) + " (" + kept_file + ")";
    XMS::AddConflict(XMS::ConflictKind::Name, subject.c_str(), loser.c_str(), winner.c_str());
    return true;
}
} // namespace

void read_definitions(const DefinitionFiles& files, const TakeDefinition& take)
{
    xr_vector<xr_string> names;
    xr_flat_hash_map<shared_str, size_t> file_of; // by the ids that are taken
    bool conflicts = false;

    const int count = _GetItemCount(files.names);
    for (int i = 0; i < count; ++i)
    {
        string_path name;
        names.push_back(xr_string(_GetItem(files.names, i, name)) + ".xml");
        const xr_string& file = names.back();

        XMLDocument xml;
        xml.IgnoreMissingEndTagError(files.unclosed);
        if (!xml.Load(CONFIG_PATH, "gameplay", file.c_str(), files.needed) || !xml.GetRoot())
            continue;

        for (CONST_XML_NODE node = xml.GetRoot()->FirstChild(files.tag); node; node = node->NextSibling(files.tag))
        {
            const shared_str id = xml.ReadAttrib(node, "id", nullptr);
            if (!id.size())
                continue;

            if (const auto [known, fresh] = file_of.emplace(id, names.size() - 1); fresh)
                take(xml, node, id);
            else
                conflicts |= report_duplicate(files.tag, id, names[known->second], file);
        }
    }
    // The configs are read after the modules' report was written.
    if (conflicts)
        XMS::WriteReport();
}

xr_vector<shared_str> read_texts(const XMLDocument& xml, CONST_XML_NODE node, pcstr tag)
{
    xr_vector<shared_str> texts;
    for (CONST_XML_NODE child = node->FirstChild(tag); child; child = child->NextSibling(tag))
        texts.emplace_back(xml.Read(child, ""));
    return texts;
}

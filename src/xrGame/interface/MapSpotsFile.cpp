// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/MapSpotsFile.h"

#include "level/map_manager.h"
#include "xrCore/XMS/xms_xml.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/ui_defs.h"

MapSpotsFile::MapSpotsFile(CMapManager& manager) : m_manager(manager) { Read(); }

void MapSpotsFile::Read()
{
    m_xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "map_spots.xml");
    if (!m_patch.empty())
        XMS::ApplyXmlPatchText(m_xml, m_patch.c_str(), m_patch_owner.c_str());
    m_manager.OnSpotsRead(m_xml, UICore::get_current_kx());
}

void MapSpotsFile::SetPatch(const pcstr patch, const pcstr owner_id)
{
    if (m_patch == (patch ? patch : ""))
        return;
    m_patch = patch ? patch : "";
    m_patch_owner = owner_id ? owner_id : "";
    Read();
}

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrEngine/device.h"
#include "xrUICore/XML/xrUIXmlParser.h"

class CMapManager;

// map_spots.xml for this screen: the maps make their windows of it, and the locations have their types from it. It is read
// again when the interface is another one.
class MapSpotsFile final : public CUIResetNotifier
{
public:
    explicit MapSpotsFile(CMapManager& manager);

    void OnUIReset() override { Read(); }
    // The look a module's PDA layout gives the spots: an <xms-patch>, laid over the file now and whenever it is read
    // again. Empty leaves the file alone.
    void SetPatch(pcstr patch, pcstr owner_id);

    CUIXml& Xml() { return m_xml; }

private:
    void Read();

    CMapManager& m_manager;
    CUIXml m_xml;
    xr_string m_patch;
    xr_string m_patch_owner;
};

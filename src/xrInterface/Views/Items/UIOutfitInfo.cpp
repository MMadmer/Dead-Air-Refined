// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Items/UIOutfitInfo.h"

#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

bool CUIOutfitInfo::InitFromXml(CUIXml& xml)
{
    if (!xml.NavigateToNode("outfit_info", 0))
        return false;
    ReadBlock(xml, "outfit_info");
    UIHelper::CreateStatic(xml, "outfit_info:caption", this, false);

    SRow& condition = AddRow("condition");
    condition.sign = UIHelper::CreateStatic(xml, "outfit_info:static_condition", condition.cell, false);
    UIHelper::CreateStatic(xml, "outfit_info:cap_condition", condition.cell, false);
    ReadBar(xml, "outfit_info:progress_condition", condition);
    ReadValue(xml, "outfit_info:cap_condition2", condition, " %");

    for (const pcstr name : {"burn_immunity", "shock_immunity", "chemical_burn_immunity", "radiation_immunity", "telepatic_immunity",
             "strike_immunity", "wound_immunity", "explosion_immunity", "fire_wound_immunity"})
    {
        string256 path, part;
        strconcat(path, "outfit_info:", name);
        if (!xml.NavigateToNode(path, 0))
            continue;
        SRow& row = AddRow(name);
        row.stacked = true;
        row.sign = UIHelper::CreateStatic(xml, path, row.cell);
        row.cell->SetHeight(row.sign->GetHeight());
        if (xml.NavigateToNode(strconcat(part, path, ":text"), 0))
            row.caption = row.sign;

        // what stands in the node of a row is placed from the corner of the row
        ReadBar(xml, strconcat(part, path, ":progress_immunity"), row);
        if (!row.bar)
            ReadValue(xml, strconcat(part, path, ":static_value"), row, "");
    }
    return true;
}

void CUIOutfitInfo::ShowArmour(const ui::ItemCard& card)
{
    ShowScales(card.scales);
    SetHeight(RowsBottom());
}

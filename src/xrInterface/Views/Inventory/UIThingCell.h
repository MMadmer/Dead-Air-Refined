// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A thing in a window of the scripts: its picture, how worn it is or how much of it is left, how many there are, how
// much it adds. The places of the parts are the layout's; a part without a node is not shown.
#pragma once

#include "xrUICore/Static/UIStatic.h"

class CUIItemIcon;
class CUIProgressBar;
class CUIXml;

class CUIThingCell final : public CUIStatic
{
    using inherited = CUIStatic;

public:
    CUIThingCell() : CUIStatic("CUIThingCell") {}

    // <path x y width height>
    //     <picture x y width height cell="how high a cell of the thing is at the most"/>
    //     <wear> a progress bar </wear> <count> a number </count> <gain><shape kind="ticks" segment gap/></gain>
    // </path>
    void Init(CUIXml& xml, pcstr path, int index = 0);

    // False: there is no such thing, and the cell is empty.
    bool ShowObject(u16 id);
    bool ShowSection(pcstr section);
    void Clear();

    // One is not written.
    void SetCount(int count);
    // A tick for each per cent.
    void SetGain(int percent);
    // A thing that is not there or cannot be used now.
    void SetDim(bool dim);

    pcstr GetDebugType() override { return "CUIThingCell"; }

private:
    CUIItemIcon* m_picture{};
    CUIProgressBar* m_wear{};
    CUIStatic* m_count{};
    CUIStatic* m_gain{};
    float m_cell{};
    float m_wear_width{}, m_gain_width{};
    float m_gain_step{}; // from a tick to the next one, in units of height
    Frect m_count_place{};

    DECLARE_SCRIPT_REGISTER_FUNCTION(CUIStatic);
};

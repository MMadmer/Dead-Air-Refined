// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The thing on the bench of a technician as large as its place lets it be: cut from a sheet of large pictures, else the
// picture of the item.
#pragma once

#include "xrInterface/Model/Workshop.h"
#include "xrUICore/Static/UIStaticItem.h"
#include "xrUICore/Windows/UIWindow.h"

class CUIXml;

class CUIBenchPicture final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    CUIBenchPicture() : CUIWindow("CUIBenchPicture") {}

    // <path x y width height cell="how high a cell of an item is at the most" color="$..."/>. `pictures`: a node of
    // large pictures by the section of a thing, for those whose settings name none.
    void Init(CUIXml& xml, pcstr path, int index, pcstr pictures);

    using inherited::Show;
    void Show(const ui::BenchView& bench);

    // It is a large picture and not an item's.
    [[nodiscard]] bool Large() const { return m_size.x > 0.f; }
    // The proportions of the picture, height to width, in units of height.
    [[nodiscard]] float Proportions() const;
    // Where a point of the scheme stands on the picture, from the corner of the window.
    [[nodiscard]] Fvector2 At(const Fvector2& point) const;

    void Draw() override;
    pcstr GetDebugType() override { return "CUIBenchPicture"; }

private:
    struct Sheet
    {
        shared_str section, texture;
        Frect piece{};
    };

    [[nodiscard]] Frect Place() const;

    xr_vector<Sheet> m_sheets;
    ui::ItemView m_item;
    CUIStaticItem m_piece;
    Fvector2 m_size{}; // of the piece; none: the picture of the item is shown
    Fvector2 m_span{};
    float m_cell{};
    u32 m_color{0xFFFFFFFF};
};

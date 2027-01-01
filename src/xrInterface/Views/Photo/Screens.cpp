// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/Screens.h"

#include "xrInterface/Model/Photo.h"
#include "xrInterface/Views/Photo/UIPhotoWnd.h"

namespace
{
// Without a game: a page with a row of every kind.
void tell_photo()
{
    ui::Photo& model = ui::photo();
    model.pages.Set([] { return xr_vector<shared_str>(8, shared_str("st_photo_page_camera")); });
    using Kind = ui::PhotoRow::Kind;
    xr_vector<ui::PhotoRow> rows;
    for (u32 i = 0; i < 8; ++i)
        rows.push_back({.id = i, .kind = Kind(i % 4), .caption = "Something", .words = "24", .share = float(i) / 7.f});
    model.rows.Set(std::move(rows));
    model.aspect = 1.f;
    model.guides = ui::PhotoGuides::Thirds;
    model.focused = true;
}

CUIWindow* make_photo()
{
    if (!ui::photo().pages)
        tell_photo();
    auto* window = xr_new<CUIPhotoWnd>();
    if (!window->Init())
        xr_delete(window);
    return window;
}

constexpr SScreen photo_screens[] = {
    {"photo_mode", "ui_photo.xml", make_photo},
};
} // namespace

extern const std::span<const SScreen> g_screens_photo;
const std::span<const SScreen> g_screens_photo{photo_screens};

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The pages the scripts put into the PDA, by the names of their layouts.

#include "pch.hpp"

#include "xrInterface/Views/Pda/UIContactsWnd.h"
#include "xrInterface/Views/Pda/UIEncyclopediaWnd.h"
#include "xrInterface/Views/Pda/UIPdaPage.h"
#include "xrInterface/Views/Pda/UIRelationsWnd.h"

namespace
{
template <typename Page>
CUIWindow* page_with_layout()
{
    auto page = xr_make_unique<Page>();
    return page->Init() ? page.release() : nullptr;
}

struct ScriptPage
{
    pcstr name;
    CUIWindow* (*make)();
};

constexpr ScriptPage script_pages[] = {
    {"pda_relations", &page_with_layout<CUIRelationsWnd>},
    {"pda_contacts", &page_with_layout<CUIContactsWnd>},
    {"pda_encyclopedia", &page_with_layout<CUIEncyclopediaWnd>},
};
} // namespace

CUIWindow* pda::make_page(const pcstr name)
{
    for (const ScriptPage& page : script_pages)
        if (!xr_strcmp(page.name, name))
            return page.make();
    return nullptr;
}

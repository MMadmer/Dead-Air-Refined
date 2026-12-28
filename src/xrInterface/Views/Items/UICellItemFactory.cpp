#include "pch.hpp"
#include "xrInterface/Views/Items/UICellItemFactory.h"
#include "xrInterface/Views/Items/UICellItem.h"

CUICellItem* create_cell_item(const ui::ItemView& view) { return xr_new<CUICellItem>(view); }

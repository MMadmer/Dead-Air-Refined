#pragma once

#include "xrInterface/Model/Items.h"

class CUICellItem;

// The caller owns the cell.
CUICellItem* create_cell_item(const ui::ItemView& view);

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/ViewModel.h"

namespace ui
{
void Model::Refresh()
{
    if (!m_source || m_asked == Device.dwFrame)
        return;
    m_asked = Device.dwFrame;
    m_source();
}

bool Binder::Show(Model& model)
{
    model.Refresh();
    if (model.Changed() <= m_seen)
        return false;
    // What a setter changes in the model is shown the next time.
    const u32 seen = std::exchange(m_seen, Stamp::Now());
    bool any = false;
    for (const Row& row : m_rows)
    {
        if (row.part->Changed() <= seen)
            continue;
        row.show();
        any = true;
    }
    return any;
}
} // namespace ui

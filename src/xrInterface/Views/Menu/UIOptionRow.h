// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrUICore/Static/UIStatic.h"

// A row of the options: a name and a control in it. The whole row is lit under the cursor. A closed one keeps its control from
// being changed, its name fades, and the gamepad stands on the row itself: the pane beside says why it is closed.
class CUIOptionRow final : public CUIStatic
{
public:
    CUIOptionRow();
    ~CUIOptionRow() override;

    // The name, a child of the row.
    void SetCaption(CUIStatic* caption);
    [[nodiscard]] CUIStatic* Caption() const { return m_caption; }
    void SetClosed(bool closed);

    pcstr GetDebugType() override { return "CUIOptionRow"; }

protected:
    u8 ShapeLook() const override;

private:
    CUIStatic* m_caption{};
    u32 m_open_color{};
    bool m_closed{};
};

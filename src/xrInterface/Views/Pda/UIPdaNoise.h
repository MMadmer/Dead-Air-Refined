// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrUICore/Windows/UIWindow.h"

// The glass of the PDA that loses its rows (docs/dead-air/PDA_3D.md): torn bands and dashes of light over what it shows,
// more of them with the interference, and the glass goes dark with it. The device in the hands has it from its own shader.
class CUIPdaNoise final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    CUIPdaNoise() : CUIWindow("CUIPdaNoise") { CUIWindow::Show(false); }

    // In hundredths; `alone`: there is nothing on the glass but the noise.
    void Tell(int torn, bool alone);

    void Update() override;
    void Draw() override;

    pcstr GetDebugType() override { return "CUIPdaNoise"; }

private:
    int m_torn{};
    bool m_alone{};
    u32 m_next{};
    u32 m_seed{};
};

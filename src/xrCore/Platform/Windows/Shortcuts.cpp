// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Shortcuts.h"

#include <windows.h>

namespace Platform
{
namespace
{
template <typename Keys>
class Shortcut
{
    Keys m_own{sizeof(Keys)};
    UINT m_changed{}; // the action that sets it, once it has been set

public:
    ~Shortcut() { restore(); }

    void quiet(const UINT get, const UINT set, const DWORD feature, const DWORD keys)
    {
        if (m_changed || !SystemParametersInfoW(get, sizeof(m_own), &m_own, 0) || m_own.dwFlags & feature || !(m_own.dwFlags & keys))
            return;
        Keys changed = m_own;
        changed.dwFlags &= ~keys;
        if (SystemParametersInfoW(set, sizeof(changed), &changed, 0))
            m_changed = set;
    }

    void restore()
    {
        if (m_changed)
            SystemParametersInfoW(m_changed, sizeof(m_own), &m_own, 0);
        m_changed = 0;
    }
};

Shortcut<STICKYKEYS> s_sticky;
Shortcut<FILTERKEYS> s_filter;
Shortcut<TOGGLEKEYS> s_toggle;
} // namespace

void quiet_accessibility_shortcuts()
{
    s_sticky.quiet(SPI_GETSTICKYKEYS, SPI_SETSTICKYKEYS, SKF_STICKYKEYSON, SKF_HOTKEYACTIVE | SKF_CONFIRMHOTKEY);
    s_filter.quiet(SPI_GETFILTERKEYS, SPI_SETFILTERKEYS, FKF_FILTERKEYSON, FKF_HOTKEYACTIVE | FKF_CONFIRMHOTKEY);
    s_toggle.quiet(SPI_GETTOGGLEKEYS, SPI_SETTOGGLEKEYS, TKF_TOGGLEKEYSON, TKF_HOTKEYACTIVE | TKF_CONFIRMHOTKEY);
}

void restore_accessibility_shortcuts()
{
    s_sticky.restore();
    s_filter.restore();
    s_toggle.restore();
}
} // namespace Platform

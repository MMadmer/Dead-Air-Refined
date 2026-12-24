// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

// What Windows sets off by the keys a game is played with: Sticky Keys by five presses of Shift, Filter Keys by a held
// one, Toggle Keys by a held Num Lock. The shortcuts are off while the game runs; a feature the player has switched on
// stays on.
class AccessibilityShortcuts
{
    template <typename Keys>
    class Shortcut
    {
        Keys m_own{sizeof(Keys)};
        UINT m_changed{}; // the action that sets it, once it has been set

    public:
        void Disable(const UINT get, const UINT set, const DWORD feature, const DWORD keys)
        {
            if (!SystemParametersInfo(get, sizeof(m_own), &m_own, 0) || m_own.dwFlags & feature || !(m_own.dwFlags & keys))
                return;
            Keys quiet = m_own;
            quiet.dwFlags &= ~keys;
            if (SystemParametersInfo(set, sizeof(quiet), &quiet, 0))
                m_changed = set;
        }

        void Restore()
        {
            if (m_changed)
                SystemParametersInfo(m_changed, sizeof(m_own), &m_own, 0);
            m_changed = 0;
        }
    };

    Shortcut<STICKYKEYS> m_sticky;
    Shortcut<FILTERKEYS> m_filter;
    Shortcut<TOGGLEKEYS> m_toggle;

public:
    void Disable()
    {
        m_sticky.Disable(SPI_GETSTICKYKEYS, SPI_SETSTICKYKEYS, SKF_STICKYKEYSON, SKF_HOTKEYACTIVE | SKF_CONFIRMHOTKEY);
        m_filter.Disable(SPI_GETFILTERKEYS, SPI_SETFILTERKEYS, FKF_FILTERKEYSON, FKF_HOTKEYACTIVE | FKF_CONFIRMHOTKEY);
        m_toggle.Disable(SPI_GETTOGGLEKEYS, SPI_SETTOGGLEKEYS, TKF_TOGGLEKEYSON, TKF_HOTKEYACTIVE | TKF_CONFIRMHOTKEY);
    }

    void Restore()
    {
        m_sticky.Restore();
        m_filter.Restore();
        m_toggle.Restore();
    }

    ~AccessibilityShortcuts() { Restore(); }
};

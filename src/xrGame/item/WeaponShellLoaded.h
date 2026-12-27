// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

class CSE_Abstract;

// A gun of the kind of `Base` that remembers every round of its magazine and may be loaded shell by shell: it opens, takes
// one shell after another while there is room and nobody fires, and closes.
template <typename Base>
class CWeaponShellLoaded : public Base
{
    using inherited = Base;

public:
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Export(NET_Packet& P) override;

    void Reload() override;
    bool Action(u16 cmd, u32 flags) override;

protected:
    void OnAnimationEnd(u32 state) override;
    void OnStateAct(u32 state) override;
    void OnStateSwitch(u32 S, u32 oldState) override;

    bool HaveCartridgeInInventory(u8 cnt);
    // How many of them did not go in.
    virtual u8 AddCartridge(u8 cnt);

    bool TakeSounds(const shared_str& section, bool test) override;

private:
    // >= rather than ==: a magazine that already holds more than its size (a bad save or a
    // mod-side edit) must still count as full, or the loop adds one shell per
    // cycle for as long as the inventory lasts (141 rounds in a reported protecta).
    bool TakesShell() { return this->m_magazine.size() < u32(this->GetAmmoMagSize()) && HaveCartridgeInInventory(1); }

    void Open();
    void TakeShell();
    void Close();

    // The reload under way goes shell by shell.
    bool m_by_shell{};
    // The last shell did not go in.
    bool m_shell_left{};
    // The shell in the hand is the last one: somebody wants to fire.
    bool m_last_shell{};
};

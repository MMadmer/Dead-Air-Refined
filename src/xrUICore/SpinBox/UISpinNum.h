#pragma once

#include "xrUICore/SpinBox/UICustomSpin.h"

class XRUICORE_API CUISpinNum final : public CUICustomSpin
{
public:
    CUISpinNum() = default;

    void InitSpin(Fvector2 pos, Fvector2 size) override;

    // CUIOptionsItem
    void SetCurrentOptValue() override; // opt->current
    void SaveBackUpOptValue() override; // current->backup
    void SaveOptValue() override; // current->opt
    void UndoOptValue() override; // backup->current
    bool IsChangedOptValue() const override; // backup!=current

    void OnBtnUpClick() override;
    void OnBtnDownClick() override;

    void SetMax(int max) { m_iMax = max; };
    void SetMin(int min) { m_iMin = min; };
    int Value() const { return m_iVal; }

    pcstr GetDebugType() override { return "CUISpinNum"; }

protected:
    void SetValue(int v);
    bool CanPressUp() override;
    bool CanPressDown() override;
    void IncVal() override;
    void DecVal() override;

    int m_iMin{};
    int m_iMax{ 100 };
    int m_iStep{ 1 };
    int m_iVal{};
    int m_opt_backup_value{};
};

class XRUICORE_API CUISpinFlt final : public CUICustomSpin
{
public:
    CUISpinFlt() = default;

    void InitSpin(Fvector2 pos, Fvector2 size) override;

    // CUIOptionsItem
    void SetCurrentOptValue() override; // opt->current
    void SaveBackUpOptValue() override; // current->backup
    void SaveOptValue() override; // current->opt
    void UndoOptValue() override; // backup->current
    bool IsChangedOptValue() const override; // backup!=current

    void OnBtnUpClick() override;
    void OnBtnDownClick() override;

    void SetMax(float max);
    void SetMin(float min);

    pcstr GetDebugType() override { return "CUISpinFlt"; }

protected:
    void SetValue(float v);
    bool CanPressUp() override;
    bool CanPressDown() override;
    void IncVal() override;
    void DecVal() override;

    float m_fMin{};
    float m_fMax{ 100.0f };
    float m_fStep{ 0.1f };
    float m_fVal{};
    float m_opt_backup_value{};
};

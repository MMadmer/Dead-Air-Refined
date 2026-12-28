////////////////////////////////////////////////////////////////////////////
// Module : XR_IOConsole_get.cpp
// Created : 17.05.2008
// Author : Evgeniy Sokolov
// Description : Console`s get-functions class implementation
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "XR_IOConsole.h"
#include "xr_ioc_cmd.h"

bool CConsole::GetBool(pcstr cmd) const
{
    IConsole_Command* cc = GetCommand(cmd);
    CCC_Mask* cf = smart_cast<CCC_Mask*>(cc);
    if (cf)
    {
        return (cf->GetValue() != 0);
    }

    CCC_Integer* ci = smart_cast<CCC_Integer*>(cc);
    if (ci)
    {
        return (ci->GetValue() != 0);
    }

    CCC_Token* ct = smart_cast<CCC_Token*>(cc);
    if (ct)
        return ct->GetValue() != 0;

    return false;
}

float CConsole::GetFloat(pcstr cmd, float& min, float& max) const
{
    min = 0.0f;
    max = 0.0f;
    IConsole_Command* cc = GetCommand(cmd);
    CCC_Float* cf = smart_cast<CCC_Float*>(cc);
    if (cf)
    {
        cf->GetBounds(min, max);
        return cf->GetValue();
    }
    return 0.0f;
}

IConsole_Command* CConsole::GetCommand(pcstr cmd) const
{
    const auto it = Commands.find(cmd);
    if (it == Commands.end())
        return nullptr;
    else
        return it->second;
}

int CConsole::GetInteger(pcstr cmd, int& min, int& max) const
{
    min = 0;
    max = 1;
    IConsole_Command* cc = GetCommand(cmd);

    CCC_Integer* cf = smart_cast<CCC_Integer*>(cc);
    if (cf)
    {
        cf->GetBounds(min, max);
        return cf->GetValue();
    }
    CCC_Mask* cm = smart_cast<CCC_Mask*>(cc);
    if (cm)
    {
        min = 0;
        max = 1;
        return (cm->GetValue()) ? 1 : 0;
    }
    return 0;
}

pcstr CConsole::GetString(pcstr cmd) const
{
    IConsole_Command* cc = GetCommand(cmd);
    if (!cc)
        return nullptr;

    static IConsole_Command::TStatus stat;
    cc->GetStatus(stat);
    return stat;
}

pcstr CConsole::GetToken(pcstr cmd) const { return GetString(cmd); }

void CConsole::KeepDefaults()
{
    m_defaults.clear();
    for (const auto& [name, command] : Commands)
    {
        // a list that is not there yet has no name for its value
        if (CCC_Token* token = smart_cast<CCC_Token*>(command); token && !token->GetToken())
            continue;
        IConsole_Command::TStatus status{};
        command->GetStatus(status);
        if (*status)
            m_defaults.emplace(name, status);
    }
}

pcstr CConsole::GetDefault(pcstr cmd) const
{
    const auto found = m_defaults.find(cmd);
    return found == m_defaults.end() ? nullptr : found->second.c_str();
}

bool CConsole::GetTokenValue(pcstr cmd, u32& value) const
{
    CCC_Token* token = smart_cast<CCC_Token*>(GetCommand(cmd));
    if (!token)
        return false;

    value = token->GetValue();
    return true;
}

const xr_token* CConsole::GetXRToken(pcstr cmd) const
{
    IConsole_Command* cc = GetCommand(cmd);

    CCC_Token* cf = smart_cast<CCC_Token*>(cc);
    if (cf)
    {
        return cf->GetToken();
    }
    return nullptr;
}

Fvector* CConsole::GetFVectorPtr(pcstr cmd) const
{
    IConsole_Command* cc = GetCommand(cmd);
    CCC_Vector3* cf = smart_cast<CCC_Vector3*>(cc);
    if (cf)
    {
        return cf->GetValuePtr();
    }
    return nullptr;
}

Fvector CConsole::GetFVector(pcstr cmd) const
{
    Fvector* pV = GetFVectorPtr(cmd);
    if (pV)
    {
        return *pV;
    }
    return Fvector().set(0.0f, 0.0f, 0.0f);
}

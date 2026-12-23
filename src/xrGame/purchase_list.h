////////////////////////////////////////////////////////////////////////////
//	Module 		: purchase_list.h
//	Created 	: 12.01.2006
//  Modified 	: 12.01.2006
//	Author		: Dmitriy Iassenev
//	Description : purchase list class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrCommon/xr_flat_map.h"

class CInventoryOwner;
class CGameObject;

class CPurchaseList
{
public:
    using DEFICITS = xr_flat_map<shared_str, float>;

private:
    DEFICITS m_deficits;

private:
    void process(const CGameObject& owner, const shared_str& name, const u32& count, const float& probability);

public:
    void process(CInifile& ini_file, LPCSTR section, CInventoryOwner& owner);

public:
    IC void deficit(const shared_str& section, const float& deficit);
    IC float deficit(const shared_str& section) const;
    IC const DEFICITS& deficits() const;
};

#include "purchase_list_inline.h"

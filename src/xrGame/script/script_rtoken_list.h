////////////////////////////////////////////////////////////////////////////
//	Module 		: script_rtoken_list.h
//	Created 	: 16.07.2004
//  Modified 	: 16.07.2004
//	Author		: Dmitriy Iassenev
//	Description : Script rtoken list class
////////////////////////////////////////////////////////////////////////////

#pragma once

class CScriptRTokenList
{
public:
    using RTOKEN_LIST = xr_vector<shared_str>;

protected:
    RTOKEN_LIST m_values;

public:
    IC void add(LPCSTR value);
    IC void remove(u32 index);
    IC LPCSTR get(u32 index);
    IC u32 size();
    IC void clear();
    IC RTOKEN_LIST& tokens();

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

#include "script/script_rtoken_list_inline.h"

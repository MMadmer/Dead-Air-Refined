////////////////////////////////////////////////////////////////////////////
//	Module 		: random32.cpp
//	Created 	: 09.03.2004
//  Modified 	: 09.03.2004
//	Author		: Dmitriy Iassenev
//	Description : 32-bit peudo random number generator
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "xrCore/xrCore.h"

// The sequence is part of formats and hashes: nothing else takes its numbers here.
class CRandom32
{
    u32 m_seed;

public:
    u32 seed() const { return m_seed; }
    void seed(const u32 seed) { m_seed = seed; }
    u32 random(const u32 range)
    {
        m_seed = 0x08088405u * m_seed + 1u;
        return static_cast<u32>(static_cast<u64>(m_seed) * range >> 32);
    }
};

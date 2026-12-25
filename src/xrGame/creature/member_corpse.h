////////////////////////////////////////////////////////////////////////////
//	Module 		: member_corpse.h
//	Created 	: 24.05.2004
//  Modified 	: 14.01.2005
//	Author		: Dmitriy Iassenev
//	Description : Member corpse class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrEngine/ObjectRef.h"

class CAI_Stalker;

class CMemberCorpse
{
private:
    ObjectRef<CAI_Stalker> m_corpse;
    CAI_Stalker* m_reactor;
    u32 m_time;

public:
    CMemberCorpse(CAI_Stalker* corpse, CAI_Stalker* reactor, u32 time);
    IC bool operator==(CAI_Stalker* corpse) const;
    IC void reactor(CAI_Stalker* reactor);

public:
    IC CAI_Stalker* corpse() const;
    IC CAI_Stalker* reactor() const;
    IC u32 time() const;
    bool lost() const { return m_corpse.lost(); }
};

#include "creature/member_corpse_inline.h"

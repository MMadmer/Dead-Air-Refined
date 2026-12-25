////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_anomaly_actions.h
//	Created 	: 25.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker anomaly action classes
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "stalker_base_action.h"
#include "xrServerEntities/alife_space.h"

class CAI_Stalker;

//////////////////////////////////////////////////////////////////////////
// CStalkerActionGetOutOfAnomaly
//////////////////////////////////////////////////////////////////////////

class CStalkerActionGetOutOfAnomaly : public CStalkerActionBase
{
private:
    xr_vector<ALife::_OBJECT_ID> m_temp0;
    xr_vector<ALife::_OBJECT_ID> m_temp1;

protected:
    using inherited = CStalkerActionBase;

public:
    CStalkerActionGetOutOfAnomaly(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionDetectAnomaly
//////////////////////////////////////////////////////////////////////////

class CStalkerActionDetectAnomaly : public CStalkerActionBase
{
protected:
    using inherited = CStalkerActionBase;

public:
    CStalkerActionDetectAnomaly(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

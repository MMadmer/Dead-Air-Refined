////////////////////////////////////////////////////////////////////////////
//	Module 		: script_process.h
//	Created 	: 19.09.2003
//  Modified 	: 29.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script process class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrScriptEngine.hpp"

class CScriptEngine;
class CScriptThread;

class CScriptProcess
{
    friend class CScriptEngine;

public:
    using SCRIPT_REGISTRY = xr_vector<CScriptThread*>;

private:
    struct CScriptToRun
    {
        pstr m_script_name;
        bool m_do_string;
        bool m_reload;

        CScriptToRun(LPCSTR script_name, bool do_string, bool reload = false)
        {
            m_script_name = xr_strdup(script_name);
            m_do_string = do_string;
            m_reload = reload;
        }

        CScriptToRun(const CScriptToRun& script)
        {
            m_script_name = xr_strdup(script.m_script_name);
            m_do_string = script.m_do_string;
            m_reload = script.m_reload;
        }

        virtual ~CScriptToRun() { xr_free(m_script_name); }
    };

public:
    using SCRIPTS_TO_RUN = xr_vector<CScriptToRun>;

protected:
    CScriptEngine* scriptEngine;
    SCRIPT_REGISTRY m_scripts;
    SCRIPTS_TO_RUN m_scripts_to_run;
    shared_str m_name;
    u32 m_iterator; // Oles: iterative update

protected:
    void run_scripts();

public:
    CScriptProcess(CScriptEngine* scriptEngine, shared_str name, shared_str scripts);
    virtual ~CScriptProcess();
    void update();
    void add_script(LPCSTR script_name, bool string, bool reload);
    const SCRIPT_REGISTRY& scripts() const { return m_scripts; }
    shared_str name() const { return m_name; }
};

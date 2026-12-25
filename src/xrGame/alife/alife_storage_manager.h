////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_storage_manager.h
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator storage manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include <deque>
#include <span>
#include <string>
#include "alife/alife_surge_manager.h"

class xrServer;

class NET_Packet;
struct AsyncSaveJob;

class CALifeStorageManager : public CALifeSurgeManager
{
    friend class CALifeUpdatePredicate;

protected:
    using inherited = CALifeSurgeManager;

protected:
    string_path m_save_name;
    LPCSTR m_section;

private:
    struct SaveRequest
    {
        std::string name;
        bool update_name{};
        bool show_status{true};
    };
    std::deque<SaveRequest> m_save_requests;

    // Takes the oldest of the saves asked for, if there is one; false when that failed.
    bool take_requested_save();
    bool take_save(LPCSTR save_name, bool update_name, bool show_status, const CTimer& capture);
    bool capture_world(AsyncSaveJob& job, const CTimer& capture);
    void load(void* buffer, const u32& buffer_size, LPCSTR file_name, u64 save_id,
        bool custom_present, std::span<const u8> custom_data,
        bool custom_backup_present, std::span<const u8> custom_backup_data);

public:
    CALifeStorageManager(xrServer* server, LPCSTR section);
    virtual ~CALifeStorageManager();
    // Once a frame: takes a save that was asked for and says how the written ones went. False when one of them failed.
    static bool process_saves();
    static bool wait_for_pending_saves();
    // The caller stands in the middle of a save being taken: it is a script that is asked for its part.
    static bool save_capture_active();
    // A save is asked for, being taken or written, or nobody has said yet how it went.
    static bool save_in_flight();
    static bool validate_load_companions(LPCSTR save_name);
    bool load(LPCSTR save_name = 0);
    // Takes the world as it is now; a thread of its own writes it.
    bool save(LPCSTR save_name = 0, bool update_name = true, bool show_status = true);
    void request_save(pcstr name, bool update_name, bool show_status);
};

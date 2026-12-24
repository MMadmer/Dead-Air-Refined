// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/XML/XMLDocument.hpp"
#include "xrCore/xrstring.h"

class CGameObject;

// What the scripts and the infos have to do with a phrase, a dialog or an info: when it may be used and what follows.
class CDialogScriptHelper
{
public:
    void Load(const XMLDocument& xml, CONST_XML_NODE node);

    bool Precondition(const CGameObject* speaker, const CGameObject* listener, pcstr dialog, pcstr phrase, pcstr next) const;
    void Action(const CGameObject* speaker, const CGameObject* listener, pcstr dialog, pcstr phrase) const;
    // Of an info, which concerns one person.
    void Action(const CGameObject* owner) const;

    // The text the script gives instead of this one.
    shared_str GetScriptText(const shared_str& text, const CGameObject* first, const CGameObject* second, pcstr dialog,
        pcstr phrase) const;

    void AddPrecondition(pcstr function) { m_preconditions.emplace_back(function); }
    void AddAction(pcstr function) { m_actions.emplace_back(function); }
    void AddHasInfo(pcstr info) { m_has_infos.emplace_back(info); }
    void AddDontHasInfo(pcstr info) { m_lacks_infos.emplace_back(info); }
    void AddGiveInfo(pcstr info) { m_gives_infos.emplace_back(info); }
    void AddDisableInfo(pcstr info) { m_takes_infos.emplace_back(info); }
    void SetScriptText(pcstr function) { m_text = function; }

private:
    bool CheckInfos() const;
    void TransferInfos() const;

    // Names of functions.
    xr_vector<shared_str> m_preconditions;
    xr_vector<shared_str> m_actions;
    shared_str m_text;

    xr_vector<shared_str> m_has_infos;
    xr_vector<shared_str> m_lacks_infos;
    xr_vector<shared_str> m_gives_infos;
    xr_vector<shared_str> m_takes_infos;

    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

// The text of a phrase by the function of its <script_text>: nil is an empty one. `text` when the function is not there
// or fails.
shared_str phrase_script_text(
    const shared_str& function, const shared_str& text, const CGameObject* person, pcstr dialog, pcstr phrase);

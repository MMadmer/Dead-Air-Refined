// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "level/space_restriction_manager.h"

#include "level/space_restriction_shape.h"
#include "object/space_restrictor.h"

#include <algorithm>
#include <utility>
#include "object/GameObject.h"
#include "level/space_restriction_snapshot.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\restrictions.ltx
struct RestrictionLists
{
    u32 kept;

    void Read(const Tuning::Section& in) { in(kept, "kept"); }
};
const Tuning::Table<RestrictionLists> g_restriction_lists{"engine_restrictions"};

xr_vector<shared_str> restrictor_names(const shared_str& list)
{
    xr_vector<shared_str> names;
    _SequenceToList(names, list.c_str());
    return names;
}

bool is_named(const xr_vector<shared_str>& names, const shared_str& name)
{
    return std::find(names.begin(), names.end(), name) != names.end();
}
} // namespace

CSpaceRestrictionManager::CSpaceRestrictionManager() = default;
CSpaceRestrictionManager::~CSpaceRestrictionManager() { clear(); }

void CSpaceRestrictionManager::clear()
{
    for (Client* client : m_clients)
    {
        client->m_manager = nullptr;
        client->m_restriction = nullptr;
    }
    m_clients.clear();
    m_combinations.clear();
    m_restrictors.clear();
    m_default_out.clear();
    m_default_in.clear();
    m_defaults_changed = false;
    m_changed = false;
}

// ---- The restrictors of the level ----

const IRestrictor* CSpaceRestrictionManager::restrictor(const shared_str& name) const
{
    const auto found = m_restrictors.find(name);
    return found != m_restrictors.end() ? found->second.get() : nullptr;
}

void CSpaceRestrictionManager::register_restrictor(
    CSpaceRestrictor* restrictor, const RestrictionSpace::ERestrictorTypes& type)
{
    const shared_str name = restrictor->cName();
    change_restrictor(name, std::make_unique<CSpaceRestrictionShape>(*restrictor));

    if (std::erase(m_default_out, name) + std::erase(m_default_in, name) != 0)
        m_defaults_changed = true;
    if (type != RestrictionSpace::eDefaultRestrictorTypeNone)
    {
        // This preserves the optimized Dead Air x86 behavior for every nonzero legacy type.
        (type == RestrictionSpace::eDefaultRestrictorTypeOut ? m_default_out : m_default_in).push_back(name);
        m_defaults_changed = true;
    }
}

void CSpaceRestrictionManager::unregister_restrictor(CSpaceRestrictor* restrictor)
{
    const shared_str name = restrictor->cName();
    if (!m_restrictors.contains(name))
        return;
    change_restrictor(name, nullptr);
    if (std::erase(m_default_out, name) + std::erase(m_default_in, name) != 0)
        m_defaults_changed = true;
}

void CSpaceRestrictionManager::change_restrictor(
    const shared_str& name, std::unique_ptr<CSpaceRestrictionShape> restrictor)
{
    for (auto& [lists, combination] : m_combinations)
        if (combination.minds(name))
            combination.forget();
    if (restrictor)
        m_restrictors[name] = std::move(restrictor);
    else
        m_restrictors.erase(name);
    for (auto& [lists, combination] : m_combinations)
        if (combination.minds(name))
            combination.meet();
    m_changed = true;
}

void CSpaceRestrictionManager::settle()
{
    const bool defaults_changed = std::exchange(m_defaults_changed, false);
    if (!std::exchange(m_changed, false))
        return;
    if (defaults_changed)
        for (Client* client : m_clients)
            compose(*client);
    for (auto& [lists, combination] : m_combinations)
        if (combination.clients)
            combination.make_ahead();
    collect_garbage(defaults_changed);
}

shared_str CSpaceRestrictionManager::default_out_restrictions() const { return _ListToSequence(m_default_out); }
shared_str CSpaceRestrictionManager::default_in_restrictions() const { return _ListToSequence(m_default_in); }

// ---- Who minds them ----

void CSpaceRestrictionManager::restrict(Client& client, const shared_str& out, const shared_str& in)
{
    client.m_base_out = out;
    client.m_base_in = in;
    compose(client);
    if (!client.m_manager)
    {
        client.m_manager = this;
        m_clients.push_back(&client);
    }
    m_changed = true;
}

void CSpaceRestrictionManager::compose(Client& client)
{
    // What it may not enter by its own list does not hold it in, and the other way round.
    RestrictorNames all_out = restrictor_names(client.m_base_out), all_in = restrictor_names(client.m_base_in);
    const size_t own_out = all_out.size(), own_in = all_in.size();
    const auto add_defaults = [](RestrictorNames& names, const RestrictorNames& defaults, const RestrictorNames& others, const size_t own) {
        for (const shared_str& name : defaults)
            if (!is_named(names, name) && std::find(others.begin(), others.begin() + own, name) == others.begin() + own)
                names.push_back(name);
    };
    add_defaults(all_out, m_default_out, all_in, own_in);
    add_defaults(all_in, m_default_in, all_out, own_out);

    Combination* minded = combination(all_out, all_in);
    if (minded)
        ++minded->clients;
    release(client.m_restriction);
    client.m_restriction = minded;
}

void CSpaceRestrictionManager::unrestrict(Client& client)
{
    if (!client.m_manager)
        return;
    release(client.m_restriction);
    client.m_restriction = nullptr;
    client.m_manager = nullptr;
    std::erase(m_clients, &client);
    m_changed = true;
}

void CSpaceRestrictionManager::add_restrictions(Client& client, const shared_str& out, const shared_str& in)
{
    const auto joined = [](const shared_str& list, const shared_str& more) {
        RestrictorNames names = restrictor_names(list);
        for (const shared_str& name : restrictor_names(more))
            if (!is_named(names, name))
                names.push_back(name);
        return _ListToSequence(names);
    };
    restrict(client, joined(client.m_base_out, out), joined(client.m_base_in, in));
}

void CSpaceRestrictionManager::remove_restrictions(Client& client, const shared_str& out, const shared_str& in)
{
    const auto without = [](const shared_str& list, const shared_str& less) {
        const RestrictorNames gone = restrictor_names(less);
        RestrictorNames names = restrictor_names(list);
        std::erase_if(names, [&](const shared_str& name) { return is_named(gone, name); });
        return _ListToSequence(names);
    };
    restrict(client, without(client.m_base_out, out), without(client.m_base_in, in));
}

bool CSpaceRestrictionManager::restriction_presented(const shared_str& restrictions, const shared_str& restriction)
{
    return is_named(restrictor_names(restrictions), restriction);
}

// ---- What is minded together ----

CSpaceRestrictionManager::Combination* CSpaceRestrictionManager::combination(RestrictorNames& out, RestrictorNames& in)
{
    if (out.empty() && in.empty())
        return nullptr;
    std::sort(out.begin(), out.end());
    std::sort(in.begin(), in.end());
    const std::pair names{std::move(out), std::move(in)};
    return &m_combinations.try_emplace(names, *this, names.first, names.second).first->second;
}

void CSpaceRestrictionManager::release(Combination* combination)
{
    if (combination && !--combination->clients)
        combination->left_at = Device.dwTimeGlobal;
}

// A creature often comes back to a list it had, but not to one with other restrictors of everybody in it.
void CSpaceRestrictionManager::collect_garbage(const bool defaults_changed)
{
    std::erase_if(m_combinations, [&](const auto& entry) {
        const Combination& combination = entry.second;
        return !combination.clients && !combination.is_being_made() &&
            (defaults_changed || Device.dwTimeGlobal >= combination.left_at + g_restriction_lists->kept);
    });
}

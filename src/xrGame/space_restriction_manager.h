// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The restrictors of the level by their names, and which of them every creature minds. The game thread changes it while no
// worker asks; what the creatures ask is a snapshot (space_restriction_snapshot.h). What a frame changes comes to the
// creatures at once, ahead of the search for their ways (settle).
#pragma once

#include "xrServerEntities/restriction_space.h"
#include "space_restriction.h"

class CRestrictionSnapshot;
class IRestrictor;

class CSpaceRestrictionShape;
class CSpaceRestrictor;

class CSpaceRestrictionManager
{
    struct Combination : CSpaceRestriction
    {
        using CSpaceRestriction::CSpaceRestriction;

        u32 clients{};
        u32 left_at{}; // when nobody minded it any more
    };

public:
    // What one creature minds.
    class Client
    {
    public:
        Client() = default;
        Client(const Client&) = delete;
        ~Client()
        {
            if (m_manager)
                m_manager->unrestrict(*this);
        }

        // Nothing: it may go everywhere. While workers ask, it stays what it is.
        const CRestrictionSnapshot* snapshot() const { return m_restriction ? m_restriction->snapshot() : nullptr; }

        // The lists with the restrictors everybody minds, and without them.
        shared_str out_restrictions() const { return m_restriction ? m_restriction->out_restrictions() : shared_str(""); }
        shared_str in_restrictions() const { return m_restriction ? m_restriction->in_restrictions() : shared_str(""); }
        const shared_str& base_out_restrictions() const { return m_base_out; }
        const shared_str& base_in_restrictions() const { return m_base_in; }

    private:
        friend class CSpaceRestrictionManager;

        CSpaceRestrictionManager* m_manager{};
        Combination* m_restriction{};
        shared_str m_base_out;
        shared_str m_base_in;
    };

    CSpaceRestrictionManager();
    ~CSpaceRestrictionManager();
    CSpaceRestrictionManager(const CSpaceRestrictionManager&) = delete;

    // A restrictor of the level; said again, it is one of another type.
    void register_restrictor(CSpaceRestrictor* restrictor, const RestrictionSpace::ERestrictorTypes& type);
    void unregister_restrictor(CSpaceRestrictor* restrictor);
    // Null while none of the name is on the level.
    const IRestrictor* restrictor(const shared_str& name) const;

    void restrict(Client& client, const shared_str& out, const shared_str& in);
    void add_restrictions(Client& client, const shared_str& out, const shared_str& in);
    void remove_restrictions(Client& client, const shared_str& out, const shared_str& in);
    void unrestrict(Client& client);
    // The changes since the last time: the restrictors everybody minds are put into everybody's lists, and what is minded
    // and not known yet is begun in the background.
    void settle();
    void clear();

    // The lists everybody minds.
    shared_str default_out_restrictions() const;
    shared_str default_in_restrictions() const;

    static bool restriction_presented(const shared_str& restrictions, const shared_str& restriction);

#ifdef DEBUG
    template <typename F>
    void for_each_border(const F& draw) const
    {
        for (const auto& [lists, combination] : m_combinations)
            if (const CRestrictionSnapshot* snapshot = combination.clients ? combination.snapshot() : nullptr)
                draw(snapshot->border().nodes());
    }
#endif

private:
    using RestrictorNames = xr_vector<shared_str>;

    xr_map<shared_str, std::unique_ptr<CSpaceRestrictionShape>> m_restrictors;
    RestrictorNames m_default_out;
    RestrictorNames m_default_in;
    xr_map<std::pair<RestrictorNames, RestrictorNames>, Combination> m_combinations; // by the names in the order of their pointers
    xr_vector<Client*> m_clients;
    // Since the last settle().
    bool m_defaults_changed{};
    bool m_changed{};

    Combination* combination(RestrictorNames& out, RestrictorNames& in);
    // Finds what the creature minds by its own lists and those of everybody.
    void compose(Client& client);
    void release(Combination* combination);
    void collect_garbage(bool defaults_changed);
    // Puts the restrictor of the name in the place of the one there is, or nothing.
    void change_restrictor(const shared_str& name, std::unique_ptr<CSpaceRestrictionShape> restrictor);
};

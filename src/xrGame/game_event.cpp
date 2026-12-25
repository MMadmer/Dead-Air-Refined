// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "game_event.h"
#include "Hit.h"
#include "xrServerEntities/xrMessages.h"

namespace
{
SHit read_hit(NET_Packet& P)
{
    SHit hit;
    P.r_u16(hit.whoID);
    P.r_u16(hit.weaponID);
    P.r_dir(hit.dir);
    P.r_float(hit.power);
    P.r_u16(hit.boneID);
    P.r_vec3(hit.p_in_bone_space);
    P.r_float(hit.impulse);
    hit.aim_bullet = P.r_u16() != 0;
    hit.hit_type = ALife::EHitType(P.r_u16());
    if (hit.hit_type == ALife::eHitTypeFireWound)
        P.r_float(hit.armor_piercing);
    return hit;
}

GameEvent::Release read_release(NET_Packet& P)
{
    GameEvent::Release release{ P.r_u16() };
    release.just_before_destroy = !P.r_eof() && P.r_u8();
    if (P.r_elapsed() >= sizeof(Fvector))
        release.position = P.r_vec3();
    return release;
}

GameEvent::ItemState read_item_state(NET_Packet& P)
{
    GameEvent::ItemState item{ P.r_u8() };
    if (P.r_eof())
        return item;
    item.sub_state = P.r_u8();
    P.r_advance(2 * sizeof(u8)); // the ammunition that is in
    item.next_ammo = P.r_u8();
    return item;
}

shared_str read_name(NET_Packet& P)
{
    shared_str name;
    P.r_stringZ(name);
    return name;
}
} // namespace

GameEvent GameEvent::Hit(u16 target, const SHit& hit)
{
    GameEvent event{ GE_HIT, target, hit };
    SHit& sent = std::get<SHit>(event.payload);
    sent.who = nullptr;
    sent.add_wound = false;
    if (sent.hit_type != ALife::eHitTypeFireWound)
        sent.armor_piercing = 0.f;

    const float length = sent.dir.magnitude();
    if (length > flt_min && _valid(length))
        sent.dir.div(length);
    else
        sent.dir.set(0.f, 0.f, 1.f);
    return event;
}

std::optional<GameEvent> GameEvent::Read(NET_Packet& P)
{
    P.r_u32(); // the time it was written at
    const u16 type = P.r_u16();
    const u16 dest = P.r_u16();
    const auto event = [&](Payload&& payload) { return GameEvent{ type, dest, std::move(payload) }; };

    switch (type)
    {
    case GE_DESTROY: return event({});

    case GE_OWNERSHIP_TAKE:
    case GE_TRADE_BUY:
    case GE_DIE:
    case GE_KILL_SOMEONE:
    case GE_ASSIGN_KILLER:
    case GE_ADDON_ATTACH:
    case GEG_PLAYER_ITEM2BELT:
    case GEG_PLAYER_ITEM2RUCK:
    case GEG_PLAYER_ITEM_EAT:
    case GEG_PLAYER_ACTIVATEARTEFACT:
    case GEG_PLAYER_ATTACH_HOLDER:
    case GEG_PLAYER_DETACH_HOLDER: return event(Object{ P.r_u16() });

    case GE_OWNERSHIP_REJECT:
    case GE_LAUNCH_ROCKET:
    case GE_TRADE_SELL: return event(read_release(P));

    case GE_HIT:
    case GE_HIT_STATISTIC: return Hit(dest, read_hit(P));

    case GEG_PLAYER_ITEM2SLOT: return event(ItemToSlot{ P.r_u16(), P.r_u16() });
    case GEG_PLAYER_ACTIVATE_SLOT: return event(Slot{ P.r_u16() });
    case GEG_PLAYER_WEAPON_HIDE_STATE: return event(SlotsBlock{ P.r_u16(), P.r_u8() != 0 });
    case GEG_PLAYER_DISABLE_SPRINT: return event(SprintBlock{ P.r_s8() });
    case GE_INV_ACTION: return event(Action{ P.r_u16(), P.r_u32(), P.r_s32(), P.r_s32() });

    case GE_WPN_STATE_CHANGE: return event(read_item_state(P));
    case GE_ZONE_STATE_CHANGE: return event(ZoneState{ P.r_u8() });
    case GE_CHANGE_POS: return event(Place{ P.r_vec3() });
    case GE_GRENADE_EXPLODE: // a bottle breaks without a word more
        if (P.r_eof())
            return event({});
        return event(Blast{ P.r_u16(), P.r_vec3(), P.r_vec3() });

    case GE_INFO_TRANSFER:
        P.r_u16(); // whose word it is
        return event(Info{ read_name(P), P.r_u8() != 0 });

    case GE_ADDON_DETACH:
    case GE_CHANGE_VISUAL:
    case GE_INSTALL_UPGRADE: return event(Name{ read_name(P) });

    case GE_INV_BOX_STATUS: return event(BoxStatus{ P.r_u8() == 1, P.r_u8() == 1, read_name(P) });
    case GE_INV_OWNER_STATUS: return event(CorpseStatus{ P.r_u8() == 1, P.r_u8() == 1 });
    case GE_MONEY: return event(Money{ P.r_u32() });

    case GE_TELEPORT_OBJECT: return event(Teleport{ P.r_u16(), P.r_u32(), P.r_vec3() });
    case GE_ADD_RESTRICTION:
    case GE_REMOVE_RESTRICTION:
        return event(Restriction{ P.r_u16(), RestrictionSpace::ERestrictorTypes(P.r_u32()) });
    case GE_REMOVE_ALL_RESTRICTIONS: return event(Restrictions{ RestrictionSpace::ERestrictorTypes(P.r_u32()) });
    }

    Msg("! Event [%u] to [%u] is not one the game knows", type, dest);
    return {};
}

#include "StdAfx.h"
#include "creature/ai/monsters/monster_sound_memory.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\beast_senses.ltx
struct SoundWorth
{
    int by_kind, by_metre, by_second, by_power;

    void Read(const Tuning::Section& in)
    {
        in(by_kind, "by_kind");
        in(by_metre, "by_metre");
        in(by_second, "by_second");
        in(by_power, "by_power");
    }
};
const Tuning::Table<SoundWorth> g_sound_worth{"engine_beast_sound"};
} // namespace

#define CHECK_SOUND_TYPE(a, b, c) \
    {                             \
        if ((a & b) == b)         \
            return c;             \
    }

TSoundDangerValue SoundElem::ConvertSoundType(ESoundTypes stype)
{
    if (((stype & SOUND_TYPE_WEAPON) != SOUND_TYPE_WEAPON) && ((stype & SOUND_TYPE_MONSTER) != SOUND_TYPE_MONSTER) &&
        ((stype & SOUND_TYPE_WORLD) != SOUND_TYPE_WORLD))
        return NONE_DANGEROUS_SOUND;

    CHECK_SOUND_TYPE(stype, SOUND_TYPE_WEAPON_RECHARGING, WEAPON_RECHARGING);
    CHECK_SOUND_TYPE(stype, SOUND_TYPE_WEAPON_SHOOTING, WEAPON_SHOOTING);
    CHECK_SOUND_TYPE(stype, SOUND_TYPE_ITEM_TAKING, WEAPON_TAKING);
    CHECK_SOUND_TYPE(stype, SOUND_TYPE_ITEM_HIDING, WEAPON_HIDING);
    CHECK_SOUND_TYPE(stype, SOUND_TYPE_WEAPON_EMPTY_CLICKING, WEAPON_EMPTY_CLICKING);
    CHECK_SOUND_TYPE(stype, SOUND_TYPE_WEAPON_BULLET_HIT, WEAPON_BULLET_RICOCHET);
    CHECK_SOUND_TYPE(stype, SOUND_TYPE_MONSTER_DYING, MONSTER_DYING);
    CHECK_SOUND_TYPE(stype, SOUND_TYPE_MONSTER_INJURING, MONSTER_INJURING);
    CHECK_SOUND_TYPE(stype, SOUND_TYPE_MONSTER_STEP, MONSTER_WALKING);

    CHECK_SOUND_TYPE(stype, SOUND_TYPE_MONSTER_TALKING, MONSTER_TALKING);
    CHECK_SOUND_TYPE(stype, SOUND_TYPE_MONSTER_ATTACKING, MONSTER_ATTACKING);
    CHECK_SOUND_TYPE(stype, SOUND_TYPE_WORLD_OBJECT_BREAKING, OBJECT_BREAKING);
    CHECK_SOUND_TYPE(stype, SOUND_TYPE_WORLD_OBJECT_COLLIDING, OBJECT_FALLING);

    return NONE_DANGEROUS_SOUND;
}

void SoundElem::CalcValue(TTime cur_time, const Fvector& cur_pos)
{
    const SoundWorth& worth = *g_sound_worth;
    value = worth.by_kind * u32(NONE_DANGEROUS_SOUND - WEAPON_SHOOTING) -
        iFloor(worth.by_metre * cur_pos.distance_to(position)) -
        worth.by_second * iFloor(float((cur_time - time) / 1000)) + worth.by_power * iFloor(power);
}

CMonsterSoundMemory::CMonsterSoundMemory() : time_memory(0), monster(nullptr)
{
    Sounds.reserve(20);
}

CMonsterSoundMemory::~CMonsterSoundMemory() {}
void CMonsterSoundMemory::init_external(CBaseMonster* M, TTime mem_time)
{
    monster = M;
    time_memory = mem_time;
}

void CMonsterSoundMemory::HearSound(const SoundElem& s)
{
    if (NONE_DANGEROUS_SOUND == s.type)
        return;
    if (DOOR_OPENING <= s.type)
        return;
    if ((s.type == MONSTER_WALKING) && !s.who)
        return;

    forget_lost();

    // поиск в массиве звука
    xr_vector<SoundElem>::iterator it;

    bool b_sound_replaced = false;
    for (it = Sounds.begin(); Sounds.end() != it; ++it)
    {
        if ((s.who == it->who) && (it->type == s.type))
        {
            if (s.time >= it->time)
            {
                *it = s;
                b_sound_replaced = true;
            }
        }
    }

    if (!b_sound_replaced)
        Sounds.push_back(s);
}

void CMonsterSoundMemory::HearSound(const IGameObject* who, int eType, const Fvector& Position, float power, TTime time)
{
    SoundElem s;
    s.SetConvert(who, eType, Position, power, time);
    s.CalcValue(time, monster->Position());

    HearSound(s);
}

void CMonsterSoundMemory::GetSound(SoundElem& s, bool& bDangerous)
{
    VERIFY(!Sounds.empty());

    // возврат самого опасного
    s = GetSound();

    if (s.type > WEAPON_EMPTY_CLICKING)
        bDangerous = false;
    else
        bDangerous = true;
}

SoundElem& CMonsterSoundMemory::GetSound()
{
    VERIFY(!Sounds.empty());

    xr_vector<SoundElem>::iterator it = std::max_element(Sounds.begin(), Sounds.end());
    return (*it);
}

struct pred_remove_nonactual_sounds
{
    TTime new_time;

    pred_remove_nonactual_sounds(TTime time) { new_time = time; }
    bool operator()(const SoundElem& x)
    {
        // удалить звуки от объектов, перешедших в оффлайн
        if (x.who.lost() || (x.who && x.who->getDestroy()))
            return true;

        // удалить 'старые' звуки
        if (x.time < new_time)
            return true;

        // удалить звуки от неживых объектов
        if (x.who)
        {
            const CEntityAlive* pE = smart_cast<const CEntityAlive*>(x.who.get());
            if (pE && !pE->g_Alive())
                return true;
        }

        return false;
    }
};

void CMonsterSoundMemory::UpdateHearing()
{
    // удаление устаревших звуков
    Sounds.erase(
        std::remove_if(Sounds.begin(), Sounds.end(), pred_remove_nonactual_sounds(Device.dwTimeGlobal - time_memory)),
        Sounds.end());

    // пересчитать value
    for (xr_vector<SoundElem>::iterator I = Sounds.begin(); I != Sounds.end(); ++I)
        I->CalcValue(Device.dwTimeGlobal, monster->Position());
}

bool CMonsterSoundMemory::get_sound_from_object(const IGameObject* obj, SoundElem& value)
{
    for (u32 i = 0; i < Sounds.size(); i++)
        if (Sounds[i].who == obj)
        {
            value = Sounds[i];
            return true;
        }

    return false;
}

void CMonsterSoundMemory::forget_lost() { erase_lost(Sounds, &SoundElem::who); }

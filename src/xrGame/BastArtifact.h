///////////////////////////////////////////////////////////////
// BastArtifact.h
// BastArtefact - артефакт мочалка
///////////////////////////////////////////////////////////////

#pragma once
#include "Artefact.h"
#include "xrEngine/Feel_Touch.h"

#include "entity_alive.h"

struct SGameMtl;
struct dContact;

using ALIVE_LIST = xr_vector<CEntityAlive*>;

class CBastArtefact : public CArtefact, public Feel::Touch
{
private:
    using inherited = CArtefact;

public:
    CBastArtefact();
    ~CBastArtefact() override;

    void Load(LPCSTR section) override;
    void shedule_Update(u32 dt) override;

    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;

    void Hit(SHit* pHDS) override;

    bool Useful() const override;

    void feel_touch_new(IGameObject* O) override;
    void feel_touch_delete(IGameObject* O) override;
    bool feel_touch_contact(IGameObject* O) override;

    bool IsAttacking() { return nullptr != m_AttakingEntity; }
protected:
    void UpdateCLChild() override;

    static void ObjectContactCallback(
        bool& do_colide, bool bo1, dContact& c, SGameMtl* /*material_1*/, SGameMtl* /*material_2*/);
    //столкновение мочалки с сущностью
    void BastCollision(CEntityAlive* pEntityAlive);

    //параметры артефакта

    //пороговое значение импульса после получения
    //которого артефакт активизируется
    float m_fImpulseThreshold;

    float m_fEnergy;
    float m_fEnergyMax;
    float m_fEnergyDecreasePerTime;
    shared_str m_sParticleName;

    float m_fRadius;
    float m_fStrikeImpulse;

    //флаг, того что артефакт получил хит
    //и теперь может совершить бросок
    bool m_bStrike;

    //список живых существ в зоне досягаемости артефакта
    ALIVE_LIST m_AliveList;
    //то, что мы ударили
    CEntityAlive* m_pHitedEntity;
    //то что атакуем
    CEntityAlive* m_AttakingEntity;

public:
    void setup_physic_shell() override;
};

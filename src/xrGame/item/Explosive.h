// Explosive.h: интерфейс для взврывающихся объектов
//
//////////////////////////////////////////////////////////////////////

#pragma once

#include "xrEngine/Render.h"
#include "xrEngine/Feel_Touch.h"
#include "xrEngine/ObjectRef.h"
#include "base/Cartridge.h"
#include "xrSound/SoundTypes.h"
#include "xrPhysics/DamageSource.h"
#include "object/BlastWave.h"
#include "object/ParticlesObject.h"
#include "object/HudSound.h"

class CGameObject;
class CPhysicsShellHolder;
struct GameEvent;
namespace combat { struct BlastSource; }

class IRender_Light;

class CExplosive : public IDamageSource
{
public:
    CExplosive();
    ~CExplosive() override;

    virtual void Load(LPCSTR section);
    virtual void Load(CInifile const* ini, LPCSTR section);

    virtual void net_Destroy();
    virtual void UpdateCL();
    virtual void Explode();
    virtual void ExplodeParams(const Fvector& pos, const Fvector& dir);

    virtual void OnEvent(const GameEvent& event);
    virtual void OnAfterExplosion();
    virtual void OnBeforeExplosion();
    void SetCurrentParentID(u16 parent_id) { m_initiator = handle_of(g_objects.find(parent_id)); }
    // Nobody's once he is gone.
    u16 CurrentParentID() const { return g_objects.holds(m_initiator) ? m_initiator.id : ObjectHandle::no_id; }
    void SetInitiator(u16 id) override { SetCurrentParentID(id); }
    u16 Initiator() override;

    virtual void GetExplVelocity(Fvector& v);
    virtual void GetExplPosition(Fvector& p);
    virtual void GetExplDirection(Fvector& d);
    virtual void GenExplodeEvent(const Fvector& pos, const Fvector& normal);
    virtual void FindNormal(Fvector& normal);
    virtual CGameObject* cast_game_object() = 0;
    virtual CExplosive* cast_explosive() { return this; }
    IDamageSource* cast_IDamageSource() override { return this; }
    // What the wave starts from.
    virtual combat::BlastSource ExplosionSource();
    virtual void GetExplosionBox(Fvector& size);
    virtual void ActivateExplosionBox(const Fvector& size, Fvector& in_out_pos);
    // The box the blast comes from, by the size of the thing that goes off.
    void SetExplosionSize(const Fvector& thing);
    virtual bool Useful() const;

protected:
    bool IsSoundPlaying() { return !!sndExplode._feedback(); }
    bool IsExploded() { return !!m_explosion_flags.test(flExploded); }
public:
    bool IsExploding() { return !!m_explosion_flags.test(flExploding); }
private:
    void StrikeByWave(CPhysicsShellHolder& object, const CBlastWave::Victim& victim);
    void LightCreate();
    void LightDestroy();

protected:

    //Alundaio: LAYERED_SND_SHOOT
    HUD_SOUND_COLLECTION_LAYERED m_layered_sounds;
    //-Alundaio

    // ID персонажа который иницировал действие
    ObjectHandle m_initiator;

    Fvector m_vExplodePos;
    Fvector m_vExplodeSize;
    Fvector m_vExplodeDir;

    //параметры взрыва
    float m_fBlastHit;
    float m_fBlastHitImpulse;
    float m_fBlastRadius;

    //параметры и количество осколков
    float m_fFragsRadius;
    float m_fFragHit;
    float m_fFragHitImpulse;
    int m_iFragsNum;

    //типы наносимых хитов
    ALife::EHitType m_eHitTypeBlast;
    ALife::EHitType m_eHitTypeFrag;

    //фактор подпроса предмета вверх взрывной волной
    float m_fUpThrowFactor;

    CBlastWave m_wave;

    //текущая продолжительность взрыва
    float m_fExplodeDuration;
    //общее время взрыва
    float m_fExplodeDurationMax;
    //Время, через которое надо сделать взрывчатку невиимой, если она не становится невидимой во время взрыва
    float m_fExplodeHideDurationMax;
    //флаг состояния взрыва
    enum : u8
    {
        flExploding       = 1 << 0,
        flExplodEventSent = 1 << 1,
        flReadyToExplode  = 1 << 2,
        flExploded        = 1 << 3,
    };
    Flags8 m_explosion_flags;
    ///////////////////////////////////////////////
    //Должен ли объект быть скрыт после взрыва: true - для всех кроме дымовой гранаты
    BOOL m_bHideInExplosion;
    bool m_bAlreadyHidden;
    virtual void HideExplosive();

    //////////////////////////////////////////////
    //для разлета осколков
    float m_fFragmentSpeed;
    CCartridge m_fragment;

    //звуки
    ref_sound sndExplode;
    ESoundTypes m_eSoundExplode;

    //эффекты и подсветка
    shared_str m_sExplodeParticles;

    //подсветка взрыва
    ref_light m_pLight;
    Fcolor m_LightColor;
    float m_fLightRange;
    float m_fLightTime;

    virtual void StartLight();
    virtual void StopLight();

    BOOL m_bDynamicParticles;
    CParticlesObject* m_pExpParticle;
    virtual void UpdateExplosionParticles();

    // эффектор
    struct
    {
        shared_str effect_sect_name;
    } effector;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

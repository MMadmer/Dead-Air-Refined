// Explosive.h: интерфейс для взврывающихся объектов
//
//////////////////////////////////////////////////////////////////////

#pragma once

#include "xrEngine/Render.h"
#include "xrEngine/Feel_Touch.h"
#include "inventory_item.h"
#include "ai_sounds.h"
#include "xrPhysics/DamageSource.h"
#include "BlastWave.h"
#include "ParticlesObject.h"

class IRender_Light;

class CExplosive : public IDamageSource
{
public:
    CExplosive();
    ~CExplosive() override;

    virtual void Load(LPCSTR section);
    virtual void Load(CInifile const* ini, LPCSTR section);

    virtual void net_Destroy();
    virtual void net_Relcase(IGameObject* O);
    virtual void UpdateCL();
    virtual void Explode();
    virtual void ExplodeParams(const Fvector& pos, const Fvector& dir);

    virtual void OnEvent(NET_Packet& P, u16 type); //{inherited::OnEvent( P, type);}
    virtual void OnAfterExplosion();
    virtual void OnBeforeExplosion();
    virtual void SetCurrentParentID(u16 parent_id) { m_iCurrentParentID = parent_id; }
    IC u16 CurrentParentID() const { return m_iCurrentParentID; }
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
    void SetExplosionSize(const Fvector& new_size);
    virtual bool Useful() const;

protected:
    bool IsSoundPlaying() { return !!sndExplode._feedback(); }
    bool IsExploded() { return !!m_explosion_flags.test(flExploded); }
public:
    bool IsExploding() { return !!m_explosion_flags.test(flExploding); }
private:
    void StrikeByWave(const CBlastWave::Victim& victim);
    void LightCreate();
    void LightDestroy();

protected:

    //Alundaio: LAYERED_SND_SHOOT
    HUD_SOUND_COLLECTION_LAYERED m_layered_sounds;
    //-Alundaio

    // ID персонажа который иницировал действие
    u16 m_iCurrentParentID;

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

    //звуки
    ref_sound sndExplode;
    ESoundTypes m_eSoundExplode;

    //размер отметки на стенах
    float fWallmarkSize;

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

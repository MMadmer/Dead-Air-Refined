#pragma once

class IKinematics;

struct SBoneProtections
{
    static constexpr cpcstr HIT_FRACTION     = "hit_fraction";
    static constexpr cpcstr HIT_FRACTION_NPC = "hit_fraction_npc";

    enum HitFractionType : u8
    {
        // Exists in SOC and CS
        HitFraction,

        // Introduced in CS, externally assigned
        // Used in outfits instead of HitFraction
        HitFractionActorCS,

        // Introduced in COP
        // Used for NPCs to distinguish from hit_frac_monster,
        // which is non-relevant to this struct
        HitFractionNPC,

        // Hit formula changed in COP, externally assigned
        HitFractionActorCOP,
    };

    struct BoneProtection
    {
        float koeff{ 1.0f };
        float armor{ 0.0f };
        bool BonePassBullet{};
    };

    // Under BI_NONE lies the word on every bone without one of its own.
    xr_map<u16, BoneProtection> m_bones_koeff;

    float m_fHitFrac{ 0.1f };
    HitFractionType m_hitFracType{ HitFractionNPC };

    [[nodiscard]] float getBoneProtection(u16 bone_id) const;
    [[nodiscard]] float getBoneArmor(u16 bone_id) const;
    [[nodiscard]] bool  getBonePassBullet(u16 bone_id) const;

    void reload(const shared_str& outfit_section, IKinematics* kinematics);
    void add(const shared_str& outfit_section, IKinematics* kinematics);

private:
    [[nodiscard]] BoneProtection of(u16 bone_id) const;
};

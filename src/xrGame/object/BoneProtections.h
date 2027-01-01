#pragma once

#include "base/combat/Damage.h"
#include "xrCore/Tuning.h"

class IGameObject;

// configs\engine\body_armour.ltx
struct BodyArmour
{
    float hit_fraction;
    void Read(const Tuning::Section& in) { in(hit_fraction, "hit_fraction"); }
};
inline const Tuning::Table<BodyArmour> g_body_armour{"engine_body_armour"};

// The armour a character wears: its bones, shared by everybody who wears the same on the same model, and the rule it counts by.
struct SBoneProtections
{
    using enum combat::HitFractionType;
    using Table = combat::BoneTable<combat::BoneArmour>;

    static constexpr cpcstr HIT_FRACTION     = "hit_fraction";
    static constexpr cpcstr HIT_FRACTION_NPC = "hit_fraction_npc";

    float m_fHitFrac{ g_body_armour->hit_fraction };
    combat::HitFractionType m_hitFracType{ HitFractionNPC };

    [[nodiscard]] float getBoneProtection(u16 bone_id) const { return m_bones->of(bone_id).protection; }
    [[nodiscard]] float getBoneArmor(u16 bone_id) const { return m_bones->of(bone_id).armour; }
    [[nodiscard]] bool  getBonePassBullet(u16 bone_id) const { return m_bones->of(bone_id).passes_bullet; }

    // The bones are those of the model that `body` has now.
    void reload(const shared_str& bone_sect, const IGameObject& body);
    void add(const shared_str& bone_sect, const IGameObject& body);

private:
    static inline const std::shared_ptr<const Table> no_armour = std::make_shared<const Table>();

    std::shared_ptr<const Table> m_bones{ no_armour };
};

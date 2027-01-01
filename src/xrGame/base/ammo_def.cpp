// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "base/ammo_def.h"
#include "base/combat/WeaponStats.h"
#include "base/section_reader.h"
#include "xrMaterialSystem/GameMtlLib.h"

AmmoDef::AmmoDef(const CInifile& ini, const shared_str& section)
{
    const SectionReader read(ini, section);
    const pcstr from = read.section();
    if (!ini.section_exist(from))
        return;

    round.m_ammoSect = section;
    round.bullet_material_idx = GMLib.GetMaterialIdx(g_strike_materials->bullet.c_str());

    SCartridgeParam& param = round.param_s;
    param.kDist = ini.r_float(from, "k_dist");
    param.kDisp = ini.r_float(from, "k_disp");
    param.kHit = ini.r_float(from, "k_hit");
    param.kImpulse = ini.r_float(from, "k_impulse");
    if (GMLib.GetLibraryVersion() >= GAMEMTL_VERSION_CS)
        param.kAP = ini.r_float(from, "k_ap");
    else
    {
        param.kPierce = ini.r_float(from, "k_pierce");
        param.kAP = ini.read_if_exists<float>(from, "k_ap", 0.f);
    }
    param.kAirRes = read.has("k_air_resistance") ? ini.r_float(from, "k_air_resistance") :
                                                   ini.r_float("bullet_manager", "air_resistance_k");
    param.buckShot = ini.r_s32(from, "buck_shot");
    param.impair = ini.r_float(from, "impair");
    param.fWallmarkSize = ini.r_float(from, "wm_size");
    R_ASSERT3(param.fWallmarkSize > 0.f, "A round leaves no mark: wm_size has to be above zero", section.c_str());
    param.u8ColorID = ini.read_if_exists<u8>(from, "tracer_color_ID", 0);

    const auto flag = [&](const u8 mask, const pcstr key, const bool otherwise) {
        round.m_flags.set(mask, ini.read_if_exists<bool>(from, key, otherwise));
    };
    round.m_flags.set(CCartridge::cfTracer, ini.r_bool(from, "tracer"));
    flag(CCartridge::cf4to1Tracer, "4to1_tracer", false);
    flag(CCartridge::cfRicochet, "allow_ricochet", true);
    flag(CCartridge::cfMagneticBeam, "magnetic_beam_shot", false);
    flag(CCartridge::cfCanBeUnlimited, "can_be_unlimited", true);
    flag(CCartridge::cfExplosive, "explosive", false);

    read(misfire_chance, "misfire_chance");
    clamp(misfire_chance, 0.f, combat::g_misfire->chance_most);
    read(rocket, "fake_grenade_name");

    box_size = u16(ini.read_if_exists<s32>(from, "box_size", 0));
    weighs_by_round = read.has("box_weight");
    costs_by_round = read.has("box_cost");
    read(empty_weight, "box_weight");
    read(empty_cost, "box_cost");
    keep_empty = weighs_by_round || costs_by_round;
    read(keep_empty, "keep_empty_box");

    float weight = 0.f;
    read(weight, "inv_weight");
    if (weighs_by_round)
        round_weight = std::max(weight, 0.f);
    else if (box_size)
        round_weight = weight / box_size;
}

u32 AmmoDef::price_of(const u32 price, const u32 rounds, const float share) const
{
    if (!costs_by_round)
        return box_size ? u32(iFloor(float(price) * float(rounds) / box_size * share + 0.5f)) : 0;

    const double total = empty_cost + double(price) * rounds * share + 0.5;
    return static_cast<u32>(std::min<double>(total, std::numeric_limits<u32>::max()));
}

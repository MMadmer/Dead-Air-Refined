#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The constants of the frame and of the view, one block of each for every shader of the game: a context fills them
// once and all the passes after read them (docs/dead-air/vulkan-native/ARCHITECTURE.md, 5.1). The headers give the
// members their names: static const float4 da_fog = da_frame.da_fog. An array or a matrix gets its name by a define, for
// an index into a copy would read all of it. A shader that declares a uniform of one of these names itself gets it
// all the same, in its own $Globals.
//
// What a pass or a draw sets is no member: it is a uniform of the shader, or one of the blocks of shared\common.h and
// common_cbuffers.h. A constant that a single shader reads stays a uniform of that shader.

#ifndef DA_FRAME_CONSTANTS_H
#define DA_FRAME_CONSTANTS_H

// Follows the view and the projection of the context.
struct da_view_constants
{
	float3x4 m_V;
	float4x4 m_P;
	float4x4 m_VP;
	float3x4 m_v2w;
	float4 fog_plane;
	float3 L_sun_dir_e;
};

// Follows the frame.
struct da_frame_constants
{
	// shared\common.h
	float4 timers;
	float4 fog_params;
	float4 fog_color;
	float4 L_ambient;
	float3 L_sun_color;
	float3 L_sun_dir_w;
	float4 L_hemi_color;
	float3 eye_position;
	float3 eye_direction;
	float4 pos_decompression_params;
	float4 pos_decompression_params2;
	float4 screen_res;
	float4 temp;
	float da_aref_u;

	// da_dither.h
	float4 da_dither;

	// da_tone.h
	float4 da_tonemap_params;
	float4 da_grade_params;

	// common_functions.h
	float4 da_foliage;

	// da_clouds.h
	float4 da_cloud_params;
	float4 da_cloud_params2;
	float4 da_cloud_front;
	float4 da_cloud_front_deck;

	// da_clouds.ps, da_clouds_march.h
	float4 da_cloud_debug;

	// da_clouds_vol.h
	float4 da_flash_a;
	float4 da_flash_m;
	float4 da_flash_b;

	// da_depth.h
	float4 da_depth_project;

	// da_display.h
	float4 da_gamma;

	// da_first_person.h, da_hzb_spd.cs
	float4 da_hud_light2;

	// da_flash.h
	float4 da_sun_dir;
	float4 da_sun_color;
	float4 da_fog_color;
	float4 da_flash_dir;
	float4 da_flash_color;
	float4 da_flash_sky;

	// da_fog_common.h
	float4 da_fog;
	float4 da_fog2;
	float4 da_sky_tint;
	float4 da_rain2;

	// da_hud_light.h
	float4 da_hud_light;

	// da_light_falloff.h
	float4 da_light_falloff;

	// da_output.h
	float4 da_output;

	// da_particle_light.h
	float4 da_particle_env;
	float4 da_particle_amb;

	// da_pbr.h
	float4 da_pbr;

	// da_prints.h
	float4 da_prints_xf;
	float4 da_prints_look;

	// da_puddles.h, water.ps
	float4 rain_params;
	float4 da_puddle_look;
	float4 da_puddle_look2;
	float4 da_puddle_look3;
	float4 da_puddle_wind;

	// da_season_common.h
	float4 da_season_day;
	float4 da_season_env;

	// da_sky_relight.h
	float4 da_sky_sun;
	float4 da_sky_drawn;

	// da_snow_common.h, da_water_field.h
	float4 da_water_map;
	float4 da_water_map2;

	// da_snow_ice.h
	float4 da_snow_ice;
	float4 da_ice_state;

	// da_sss.h
	float4 da_sss;

	// da_tree_lod.ps, lod.ps
	float4 da_lod_tune;

	// da_voxel.ps, deffer_impl_flat.ps
	float4 da_macro_var;
	float4 da_macro_var2;
	float4 da_gcover_xf;
	float4 da_gtint;
	float4 da_gtint2;

	// da_water_common.h
	float4 da_water_sea;
	float4 da_water_body;
	float4 da_water_iop;
	float4 da_water_iopb;
	float4 da_water_iop2;
	float4 da_water_iop2b;
	float4 da_underwater;
	float4 da_water_qual;
	float4x4 da_water_wave0;
	float4x4 da_water_wave1;

	// da_water_field.h
	float4 da_water_rip;

	// da_water_rings.h
	float4x4 da_wh_pos0;
	float4x4 da_wh_pos1;
	float4x4 da_wh_par0;
	float4x4 da_wh_par1;
	float4 da_wh_info;

	// da_water_ripple.h
	float4x4 da_water_wake0;
	float4x4 da_water_wake1;
	float4x4 da_water_wakep0;
	float4x4 da_water_wakep1;
	float4 da_water_wakei;

	// da_wet_glint.h
	float4 da_wet_film;

	// da_wet_walls.h
	float4 da_wet_look;

	// da_wetness.h
	float4 da_wetness;
	float4 da_wet_params;
	float4 da_wet_most;
	float4 da_wet_grid;

	// da_clouds.ps
	float4 da_rain_gaps;

	// da_wind_field.h
	float4 da_wind_field;
	float4 da_wind_state;
	float4 da_wind_field_prev;

	// da_wind_motors.h
	float4x4 da_wm_pos0;
	float4x4 da_wm_pos1;
	float4x4 da_wm_par0;
	float4x4 da_wm_par1;
	float4 da_wm_info;
	float4x4 da_wm_pos0_prev;
	float4x4 da_wm_pos1_prev;
	float4x4 da_wm_par0_prev;
	float4x4 da_wm_par1_prev;
	float4 da_wm_info_prev;

	// lmodel.h
	float4 da_spec;

	// sload.h
	float4 da_parallax;
	float4 da_parallax2;
	float4 da_parallax3;

	// da_voxel.ps, deffer_impl_flat.ps, da_snow_ice.h
	float4 da_gcanopy[16];
	float4 da_gcanopy_ref[16];
	float4 da_ice_holes[96];
};

ConstantBuffer<da_view_constants> da_view;
ConstantBuffer<da_frame_constants> da_frame;

#endif // DA_FRAME_CONSTANTS_H

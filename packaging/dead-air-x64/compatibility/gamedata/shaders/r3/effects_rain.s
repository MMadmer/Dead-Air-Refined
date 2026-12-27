-- Copyright (c) 2026 Grizzly
-- Released under the MIT licence, see License.txt

-- The rain's streaks (da_rain_sheet.cpp): quads in world space, a vertex a place, a colour and the texture's corner. A mod may
-- bring its own: docs/dead-air/MODDING.md, "Mod shaders on the Vulkan renderer".

function normal		(shader, t_base, t_second, t_detail)
	shader	: begin	("da_rain","da_rain")
			: zb	(true,false)
			: blend	(true,blend.srcalpha,blend.invsrcalpha)

	shader	: dx10texture	("s_base", t_base)
	shader	: dx10sampler	("smp_base")
	-- The soft fade's depth.
	shader	: dx10texture	("s_position", "$user$position")
	shader	: dx10sampler	("smp_nofilter")

	-- What the vertex shader lights it by (da_particle_light.h).
	shader	: dx10texture	("s_froxel_cur",    "$user$da_froxel_cur")
	shader	: dx10texture	("s_da_smoke",      "$user$da_smoke")
	shader	: dx10texture	("s_da_lights",     "$user$da_lights")
	shader	: dx10texture	("s_da_light_grid", "$user$da_light_grid")
	shader	: dx10texture	("s_tonemap",       "$user$tonemap")
	shader	: dx10texture	("env_s0",          "$user$env_s0")
	shader	: dx10texture	("env_s1",          "$user$env_s1")
	shader	: dx10sampler	("smp_rtlinear")
end

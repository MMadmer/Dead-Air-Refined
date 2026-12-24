-- [DA] Duckweed-covered standing water. Reads the engine's SECOND optical profile (see
-- water_green.ps), so a level can carry a clear stream and a green pool at once.
--
-- The archive's version of this script never bound s_image, while the shader it selects reads
-- s_image for both the reflection march and the refracted background - so on the two levels that
-- use this material the surface was sampling whatever texture the previous draw had left in the
-- slot. A texture the .s script does not name is never bound: r_dx11Texture returns silently.
local tex_base                = "water\\water_water"
local tex_nmap                = "water\\water_normal"
local tex_dist                = "water\\water_dudv"
local tex_env0                = "$user$sky0"
local tex_env1                = "$user$sky1"

-- The duckweed mat itself, as the archive authored it.
local tex_leaves              = "water\\water_foam"

function normal                (shader, t_base, t_second, t_detail)
	shader	:begin		("water_soft","water_green")
    		:sorting	(2, false)
			:blend		(true,blend.srcalpha,blend.invsrcalpha)
			:zb			(true,false)
			:distort	(true)
			:fog		(true)
			-- Two-sided. A water surface has to exist when the camera is under it, and it is one
			-- polygon either way, so nothing is drawn twice. The lua API exports no cull enum -
			-- 1 is D3DCULL_NONE.
			:dx10cullmode	(1)

	shader:dx10texture	("s_base",		tex_base)
	shader:dx10texture	("s_nmap",		tex_nmap)
	shader:dx10texture	("s_env0",		tex_env0)
	shader:dx10texture	("s_env1",		tex_env1)
	shader:dx10texture	("s_position",	"$user$position")

	shader:dx10texture	("s_leaves",	tex_leaves)
	-- The baked water field (depth, bed, metres to the nearest bank) and the ripple sim's window.
	-- Both are $user$ targets: on a level with no water, or on a tier that runs no ripple sim,
	-- they resolve to a name with no surface and sample as zero, which is what the shader's own
	-- gates expect.
	shader:dx10texture	("s_water_field",	"$user$water_field")
	shader:dx10texture	("s_water_class",	"$user$water_class")	-- running / standing water: the season's ice
	shader:dx10texture	("s_water_ripple",	"$user$water_ripple0")

	shader:dx10texture	("s_image",	"$user$ssr")	-- scene-grab RT for SSLR

	-- The lamps that reach the surface (da_light_grid.h).
	shader:dx10texture	("s_da_lights",	"$user$da_lights")
	shader:dx10texture	("s_da_light_grid",	"$user$da_light_grid")

	-- Ray traced reflections (DirectX 12, RTX): this frame's mirror requests and the traced result,
	-- read only while da_rt.x says so (names without a surface elsewhere, sampled as zero).
	shader:dx10texture	("s_rt_refl_req",	"$user$rt_refl_req")
	shader:dx10texture	("s_rt_refl",	"$user$rt_refl")

	shader:dx10sampler	("smp_base")
	shader:dx10sampler	("smp_nofilter")
	shader:dx10sampler	("smp_rtlinear")
end

-- The screen-warp element is kept so the shader still has all five, but it no longer marks the
-- surface as distorting: the water shader now refracts its own background per pixel with the
-- real surface slope, and the warp pass was a second, uncoordinated refraction over the same
-- pixels. Turning it off here also drops a whole pass over every water surface.
function l_special        (shader, t_base, t_second, t_detail)
	shader	:begin                ("waterd_soft","waterd_soft")
			:sorting        (2, true)
			:blend                (true,blend.srcalpha,blend.invsrcalpha)
			:zb                (true,false)
			:fog                (false)
			:distort        (false)

	shader: dx10color_write_enable( true, true, true, false)

	shader:dx10texture	("s_base",		tex_base)
	shader:dx10texture	("s_distort",	tex_dist)
	shader:dx10texture	("s_position",	"$user$position")

	shader:dx10sampler	("smp_base")
	shader:dx10sampler	("smp_nofilter")
end

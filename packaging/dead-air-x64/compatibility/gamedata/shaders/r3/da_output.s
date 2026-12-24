-- The finished picture of an HDR output (r4_rendertarget_phase_output.cpp): `normal` in the display's codes for the swap
-- chain, `l_special` in sRGB for the captures.

function normal (shader, t_base, t_second, t_detail)
	shader:begin	("da_fullscreen","da_output")
			: fog	(false)
			: zb 	(false,false)
	shader:dx10texture	("s_image",	"$user$base_0")
	shader:dx10texture	("s_blue_noise",	"$user$blue_noise")
end

function l_special (shader, t_base, t_second, t_detail)
	shader:begin	("da_fullscreen","da_output_sdr")
			: fog	(false)
			: zb 	(false,false)
	shader:dx10texture	("s_image",	"$user$base_0")
	shader:dx10texture	("s_blue_noise",	"$user$blue_noise")
end

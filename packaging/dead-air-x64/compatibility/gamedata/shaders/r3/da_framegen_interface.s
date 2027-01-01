-- How much of the frame the interface covers (da_framegen.cpp).

-- Before the interface is drawn: the alpha of the frame is nought, the colours stay.
function normal (shader, t_base, t_second, t_detail)
	shader:begin	("da_fullscreen","da_framegen_interface")
			: fog	(false)
			: zb 	(false,false)
			: blend	(true,blend.zero,blend.zero)
	shader:dx10color_write_enable	(false, false, false, true)
	shader:dx10texture	("s_frame",	"$user$framegen_covered")
end

-- After it: the alpha it has gathered.
function l_point (shader, t_base, t_second, t_detail)
	shader:begin	("da_fullscreen","da_framegen_interface")
			: fog	(false)
			: zb 	(false,false)
	shader:dx10texture	("s_frame",	"$user$framegen_covered")
end

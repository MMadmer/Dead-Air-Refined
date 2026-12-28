-- The marks of the objects out of the stencil (r4_rendertarget_phase_marks.cpp).

function normal (shader, t_base, t_second, t_detail)
	shader:begin	("da_fullscreen","da_marks")
			: fog	(false)
			: zb 	(false,false)
end

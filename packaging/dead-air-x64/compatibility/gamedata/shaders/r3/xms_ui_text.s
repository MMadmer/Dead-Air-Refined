-- Text of the interface drawn from outlines (xrEngine/Text/FontFaces.h); xms_ui_text.ps says how.
function normal		(shader, t_base, t_second, t_detail)
	shader:begin	("stub_notransform_t","xms_ui_text")
			: fog		(false)
			: zb 		(false,false)
			: blend		(true,blend.srcalpha,blend.invsrcalpha)
	shader:dx10texture	("s_letters", t_base)
	shader:dx10sampler	("smp_rtlinear")
end

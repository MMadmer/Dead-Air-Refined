-- The name of the level on the loading screen: its plain text worn by dead_air_refined_name.ps.
function normal		(shader, t_base, t_second, t_detail)
	shader:begin	("stub_notransform_t","dead_air_refined_name")
			: fog		(false)
			: zb 		(false,false)
			: blend		(true,blend.one,blend.invsrcalpha)
	shader:dx10texture	("s_base", t_base)
	shader:dx10sampler	("smp_rtlinear")
end

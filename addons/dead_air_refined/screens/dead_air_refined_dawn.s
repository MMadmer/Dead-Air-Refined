-- The loading screen of the module, drawn whole by dead_air_refined_dawn.ps.
function normal		(shader, t_base, t_second, t_detail)
	shader:begin	("stub_notransform_t","dead_air_refined_dawn")
			: fog		(false)
			: zb 		(false,false)
			: blend		(false,blend.one,blend.zero)
	shader:dx10texture	("s_smoke", "dead_air_refined\\loading_smoke")
	shader:dx10texture	("s_woods", "dead_air_refined\\loading_woods")
	shader:dx10texture	("s_digits", "dead_air_refined\\loading_digits")
	shader:dx10sampler	("smp_rtlinear")
end

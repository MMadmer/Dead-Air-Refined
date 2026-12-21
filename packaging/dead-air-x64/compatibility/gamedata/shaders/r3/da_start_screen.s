-- The game's start screen (configs\ui\ui_mm_start_screen.xml), drawn whole by da_start_screen.ps over the
-- static's texture (the title and the engine's lockup) and the smoke the fog is made of.
function normal		(shader, t_base, t_second, t_detail)
	shader:begin	("stub_notransform_t","da_start_screen")
			: fog		(false)
			: zb 		(false,false)
			: blend		(false,blend.one,blend.zero)
	shader:dx10texture	("s_base", t_base)
	shader:dx10texture	("s_smoke", "ui\\ui_start_smoke")
	shader:dx10sampler	("smp_base")
	shader:dx10sampler	("smp_rtlinear")
end

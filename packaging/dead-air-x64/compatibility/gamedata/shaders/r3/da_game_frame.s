-- The game's frame under a module's pause menu ([screen.<id>] game_frame, docs/dead-air/MODDING.md "Screens and music").
function normal		(shader, t_base, t_second, t_detail)
	shader:begin	("stub_notransform_t","da_game_frame")
			: fog		(false)
			: zb 		(false,false)
			: blend		(false,blend.one,blend.zero)
	shader:dx10texture	("s_base", "$user$game_frame")
	shader:dx10sampler	("smp_rtlinear")
end

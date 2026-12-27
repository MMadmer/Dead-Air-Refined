-- The cursor of the module, drawn whole by dead_air_refined_cursor.ps.
function normal		(shader, t_base, t_second, t_detail)
	shader:begin	("stub_notransform_t","dead_air_refined_cursor")
			: fog		(false)
			: zb 		(false,false)
			: blend		(true,blend.one,blend.invsrcalpha)
end

-- XMS UI shapes (xrUICore UIShape): computed per pixel in xms_ui_shape.ps, premultiplied over
-- whatever the UI drew before. The texture the UI hands over is the tile of wear of the materials.
function normal		(shader, t_base, t_second, t_detail)
	shader:begin	("xms_ui_shape","xms_ui_shape")
			: fog		(false)
			: zb 		(false,false)
			: blend		(true,blend.one,blend.invsrcalpha)
	shader:dx10texture	("s_base", t_base)
	shader:dx10sampler	("smp_base")
end

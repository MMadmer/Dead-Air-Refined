-- The channel of a discharge under the clouds (dxThunderboltRender.cpp): ribbons that face the eye, added to the picture.

function normal (shader, t_base, t_second, t_detail)
	shader:begin	("da_lightning","da_lightning")
			: sorting	(3, true)
			: blend		(true, blend.one, blend.one)
			: zb 		(true,false)
			: fog		(false)
end

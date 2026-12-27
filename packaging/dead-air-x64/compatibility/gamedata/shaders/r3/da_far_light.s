-- A torch or a camp fire that is too far away to light anything (da_far_lights.cpp): a point added to the picture.

function normal (shader, t_base, t_second, t_detail)
	shader:begin	("da_far_light","da_far_light")
			: sorting	(3, true)
			: blend		(true, blend.one, blend.one)
			: zb 		(true,false)
			: fog		(false)
end

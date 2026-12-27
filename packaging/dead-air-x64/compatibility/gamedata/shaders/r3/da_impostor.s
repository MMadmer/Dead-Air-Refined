-- Copyright (c) 2026 Grizzly
-- Released under the MIT licence, see License.txt
--
-- The impostors of the far models (docs/dead-air/CLUSTERS.md "Impostors"): a card with the pictures of the atlas.
function normal(shader, t_base, t_second, t_detail)
	shader:begin("da_impostor", "da_impostor")
		: fog(false)
		: zb(true, true)
		: dx10cullmode(1)
	shader:dx10texture("s_impostor_base", "$user$da_impostor_base")
	shader:dx10texture("s_impostor_form", "$user$da_impostor_form")
	shader:dx10texture("s_impostor_word", "$user$da_impostor_word")
	shader:dx10sampler("smp_linear")
	shader:dx10stencil(true, cmp_func.always, 255, 127, stencil_op.keep, stencil_op.replace, stencil_op.keep)
	shader:dx10stencil_ref(3)	-- a model wets itself (da_wet_model.h): the full-screen wet pass leaves it out
end

-- The shadow maps.
function l_point(shader, t_base, t_second, t_detail)
	shader:begin("da_impostor_shadow", "da_impostor_shadow")
		: fog(false)
		: zb(true, true)
		: dx10cullmode(1)
	shader:dx10texture("s_impostor_base", "$user$da_impostor_base")
	shader:dx10texture("s_impostor_form", "$user$da_impostor_form")
	shader:dx10sampler("smp_linear")
	shader:dx10color_write_enable(false, false, false, false)
end

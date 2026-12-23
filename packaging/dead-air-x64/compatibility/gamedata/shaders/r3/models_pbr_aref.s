-- Copyright (c) 2026 Grizzly
-- Released under the MIT licence, see License.txt
--
-- models\pbr_aref: models\pbr (models_pbr.s) whose base colour's coverage cuts it out, in the picture and in the
-- shadow maps.
function normal(shader, t_base, t_second, t_detail)
	shader:begin("deffer_model_bump", "deffer_pbr_aref")
		: fog(false)
	shader:dx10texture("s_base", t_base)
	shader:dx10texture("s_pbr_n", t_base .. "_n")
	shader:dx10texture("s_pbr_rma", t_base .. "_rma")
	shader:dx10sampler("smp_base")
	shader:dx10stencil(true, cmp_func.always, 255, 127, stencil_op.keep, stencil_op.replace, stencil_op.keep)
	shader:dx10stencil_ref(3)	-- a model wets itself (da_wet_model.h): the full-screen wet pass leaves it out
end

function l_point(shader, t_base, t_second, t_detail)
	shader:begin("shadow_direct_model_aref", "shadow_direct_base_aref")
		: fog(false)
		: zb(true, true)
		: aref(true, 220)
	shader:dx10texture("s_base", t_base)
	shader:dx10sampler("smp_base")
	shader:dx10sampler("smp_linear")
	shader:dx10color_write_enable(false, false, false, false)
end

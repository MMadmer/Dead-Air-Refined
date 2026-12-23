-- Copyright (c) 2026 Grizzly
-- Released under the MIT licence, see License.txt
--
-- models\pbr: a model that wears a material set (docs/dead-air/TEXTURE_MAPS.md) - the base colour t_base, its
-- normal t_base.."_n" and its surface t_base.."_rma" - shaded by its roughness and metalness (da_pbr.h).
-- models\pbr_aref (models_pbr_aref.s) tests the base colour's coverage.
function normal(shader, t_base, t_second, t_detail)
	shader:begin("deffer_model_bump", "deffer_pbr")
		: fog(false)
	shader:dx10texture("s_base", t_base)
	shader:dx10texture("s_pbr_n", t_base .. "_n")
	shader:dx10texture("s_pbr_rma", t_base .. "_rma")
	shader:dx10sampler("smp_base")
	shader:dx10stencil(true, cmp_func.always, 255, 127, stencil_op.keep, stencil_op.replace, stencil_op.keep)
	shader:dx10stencil_ref(3)	-- a model wets itself (da_wet_model.h): the full-screen wet pass leaves it out
end

-- The shadow maps.
function l_point(shader, t_base, t_second, t_detail)
	shader:begin("shadow_direct_model", "dumb")
		: fog(false)
		: zb(true, true)
	shader:dx10color_write_enable(false, false, false, false)
end

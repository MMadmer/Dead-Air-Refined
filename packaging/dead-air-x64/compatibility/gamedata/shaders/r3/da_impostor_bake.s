-- Copyright (c) 2026 Grizzly
-- Released under the MIT licence, see License.txt
--
-- The pictures of an impostor from the G-buffer its model was drawn into (da_impostor_bake.ps).
function normal(shader, t_base, t_second, t_detail)
	shader:begin("da_impostor_bake", "da_impostor_bake")
		: fog(false)
		: zb(false, false)
		: dx10cullmode(1)
	shader:dx10texture("s_sheet_position", "$user$da_impostor_position")
	shader:dx10texture("s_sheet_colour", "$user$da_impostor_colour")
	shader:dx10texture("s_sheet_depth", "$user$da_impostor_depth")
end

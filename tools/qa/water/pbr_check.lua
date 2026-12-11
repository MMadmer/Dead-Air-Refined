-- The materials of the Vulkan renderer (docs/dead-air/VULKAN_RENDERER.md, "Materials"): an AK-74 in the hands, shot as
-- the renderer draws it, with the materials' QA view (r__spec_ggx 4: red a set's metalness or the hue share of a
-- stock metal's reflection, green a set's pixels) and with the stock metals' hue off (r__pbr_metal 0).
--
--   tools\qa\dx12\Invoke-Dx12Stand.ps1 -Name pbr-stock -Scenario pbr_check -ExtraArgs '-r6 -always_active' -Tga
--
-- A run that wears a material set puts the model and the set into the rig's gamedata first (models\pbr on the HUD
-- model's body, a base colour of its own with its _n and _rma); the stock run has neither. The camera is levelled
-- first. The shots are 01 lit, 02 the QA view, 03 the specular alone, 04 the stock metals' hue off.
local stage, t0, frames, shot = 0, 0, 0, 0
local adaptation
local SHOTS = {
	{ "r__spec_ggx 1" },
	{ "r__spec_ggx 4" },
	{ "r__spec_ggx 3" },
	{ "r__spec_ggx 1", "r__pbr_metal 0" },
}

local function cmd(s) get_console():execute(s) end

local function on_update()
	if not db.actor then return end
	frames = frames + 1
	if qa_tga and frames == 1 then
		level.set_time_factor(0.0001)
		local _, _, _, h, mi = game.get_game_time():get(0, 0, 0, 0, 0, 0, 0)
		cmd("env_time_pin " .. (qa_env_pin or string.format("%d:%02d:00", h, mi - mi % 10)))
		adaptation = get_console():get_float("r2_tonemap_adaptation")
		cmd("r2_tonemap_adaptation 10")
	end
	if qa_tga and frames == 2 and qa_water_weather then level.set_weather(qa_water_weather, true) end
	if frames < 120 then return end
	local now = time_global()

	if stage == 0 then
		local c = get_console()
		printf("[qa] renderer %s", tostring(c:get_string("renderer")))
		alife():create("wpn_ak74", db.actor:position(), db.actor:level_vertex_id(), db.actor:game_vertex_id(),
			db.actor:id())
		t0 = now stage = 1
	elseif stage == 1 and now - t0 > 1500 then
		local item = db.actor:object("wpn_ak74")
		printf("[qa] pbr item %s", tostring(item ~= nil))
		if item then
			if not pcall(function() db.actor:make_item_active(item) end) then
				db.actor:move_to_slot(item, 2)
				db.actor:activate_slot(2)
			end
		end
		db.actor:set_actor_direction(-db.actor:direction():getH())
		t0 = now stage = 2
	elseif stage == 2 and now - t0 > 4000 then
		-- One configuration a shot; the dithered metal of a set settles over the temporal antialiasing's frames.
		shot = shot + 1
		if shot > #SHOTS then
			cmd("r__spec_ggx 1")
			cmd("r__pbr_metal 0.5")
			cmd("r2_tonemap_adaptation " .. tostring(adaptation or 1))
			printf("DA_WATER_PROBE_DONE")
			cmd("flush")
			stage = 9
			return
		end
		for _, s in ipairs(SHOTS[shot]) do cmd(s) end
		t0 = now stage = 3
	elseif stage == 3 and now - t0 > 700 then
		printf(string.format("[qa] pbr shot %d: %s", shot, table.concat(SHOTS[shot], "; ")))
		cmd("r__screenshot_every 1")
		stage = 4
	elseif stage == 4 then
		cmd("r__screenshot_every 0")
		-- the last shot is given time to reach the disk before the marker ends the run
		t0 = now - (shot < #SHOTS and 4000 or 2500) stage = 2
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

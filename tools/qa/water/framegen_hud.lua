-- The interface under frame generation (docs/dead-air/VULKAN_RENDERER.md 7): the view turns at an even pace with the
-- HUD on, and the window itself is asked for again and again ("[qa] SHOT hud_NN", Watch-QaShots.ps1 takes it), so that
-- rendered and generated frames are both among the pictures. The interface stands at the same place in each: the HUD with
-- the dot of the sight in the first half of them, the inventory in the second.
--
--   tools\qa\Run-WaterQa.ps1 -Name fg-hud -Scenario framegen_hud -Save qa_meadow -KeepShaderCache
--        -ExtraArgs '-always_active' -PreCommands 'r__framegen st_fg_fsr','hud_vitals st_opt_hud_always'
local c = get_console()
local shots = qa_shots or 16
local speed = qa_turn or 0.9 -- radians a second
-- The first weapon of the slots comes to the hands: its model is a part of the scene that stands still on the screen.
local function take_weapon()
	for _, slot in ipairs({ 3, 2, 1 }) do
		local item = db.actor:item_in_slot(slot)
		if item then
			db.actor:activate_slot(slot)
			printf("[qa] in the hands: %s", item:section())
			return
		end
	end
	printf("[qa] no weapon in the slots")
end
local frames, taken, t0, last, yaw = 0, 0, 0, 0, 0

local function on_update()
	if not db.actor or taken > shots then return end
	frames = frames + 1
	device():pause(false)
	local now = time_global()
	if frames == 150 then
		c:execute("g_god on")
		take_weapon()
		t0, last = now, now
	elseif frames > 150 then
		yaw = yaw + speed * (now - last) * 0.001
		last = now
		db.actor:set_actor_direction(yaw)
		if now - t0 > 6000 + taken * 900 then
			taken = taken + 1
			if taken == shots / 2 then get_hud():ShowActorMenu() end
			if taken > shots then
				printf("DA_WATER_PROBE_DONE")
			else
				printf(string.format("[qa] SHOT hud_%02d", taken))
			end
			c:execute("flush")
		end
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

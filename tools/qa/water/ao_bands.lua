-- The screen's own occlusion, which ray tracing hides: the view of a save and four views of its place from outside, each a
-- picture, and what holds the video memory (r__vram_census: which targets lie over one another). Run it with ray tracing off
-- and -vkdebug -vksync for a fault of synchronisation; -vk_no_shared_memory tells whether the memory shared by turns is it.
local stage, view, t0, frames, eye = 0, 1, 0, 0, nil
local function cmd(s) get_console():execute(s) end
local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 60 then return end
	local now = time_global()
	if stage == 0 then
		if not eye then
			eye = vector():set(device().cam_pos)
			level.set_time_factor(0.0001)
			cmd("env_time_pin 12:30:00"); cmd("r__season july")
			level.set_weather("af3_bright_clear_4", true)
		end
		if view > 1 then
			local a = (view - 2) * math.pi / 2
			local p = vector():set(eye.x + math.sin(a) * 22, eye.y + 1.5, eye.z + math.cos(a) * 22)
			local d = vector():set(eye.x - p.x, 0, eye.z - p.z)
			level.set_cam_custom_position_direction(p, vector():set(d:getH(), 0, 0), 0, false, false)
		end
		t0, stage = now, 1
	elseif stage == 1 and now - t0 > (view == 1 and 6000 or 3500) then
		cmd("r__screenshot_every 1"); if view == 2 then cmd("r__vram_census") end stage = 2
	elseif stage == 2 then
		cmd("r__screenshot_every 0"); t0, stage = now, 3
	elseif stage == 3 and now - t0 > 700 then
		view = view + 1
		if view <= 5 then stage = 0 else printf("DA_WATER_PROBE_DONE"); cmd("flush"); stage = 4 end
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

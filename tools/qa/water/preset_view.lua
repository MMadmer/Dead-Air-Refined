-- What a quality preset costs and shows: the view of a save under clear noon and under a storm at night, then the open
-- land in July from above the same place - the save's own view is inside a barn, without a tree, a blade of grass or the
-- sun in it. Each with the GPU's time, the frame rate, one picture and what holds the video memory. The preset is a
-- command before the load (tools\qa\stand\Measure-Presets.ps1), so everything a renderer is created with follows it.
--   up: metres above the save's eye, pitch: the camera's there (rad), cmds: console commands of the view
local views = {
	{ name = "noon", weather = "af3_bright_clear_4", pin = "12:30:00" },
	{ name = "storm", weather = "af3_bright_storm", pin = "22:30:00" },
	{ name = "open", weather = "af3_bright_clear_4", pin = "12:30:00", up = 12, pitch = -0.15, cmds = { "r__season july" } },
}
local stage, view, t0, frames, counted = 0, 1, 0, 0, 0

local function cmd(s) get_console():execute(s) end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 120 then return end
	local now = time_global()
	local v = views[view]
	if stage == 0 then
		level.set_time_factor(0.0001)
		cmd("env_time_pin " .. v.pin)
		level.set_weather(v.weather, true)
		for _, one in ipairs(v.cmds or {}) do cmd(one) end
		if v.up then
			local eye = device().cam_pos
			level.set_cam_custom_position_direction(vector():set(eye.x, eye.y + v.up, eye.z),
				vector():set(device().cam_dir:getH(), v.pitch, 0), 0, false, false)
		end
		cmd("r__gpu_log 0")
		t0, stage = now, 1
	elseif stage == 1 and now - t0 > (v.up and 25000 or view == 1 and 20000 or 12000) then
		printf("[qa] VIEW %s", v.name)
		cmd("r__gpu_log 100")
		counted, t0, stage = 0, now, 2
	elseif stage == 2 then
		counted = counted + 1
		if now - t0 > 10000 then
			printf(string.format("[qa] FPS %.1f over %d frames", counted * 1000 / (now - t0), counted))
			cmd("r__vram_census")
			cmd("r__screenshot_every 1")
			stage = 3
		end
	elseif stage == 3 then
		cmd("r__screenshot_every 0")
		t0, stage = now, 4
	elseif stage == 4 and now - t0 > 1500 then
		view = view + 1
		if views[view] then
			stage = 0
		else
			printf("DA_WATER_PROBE_DONE")
			cmd("flush")
			stage = 5
		end
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

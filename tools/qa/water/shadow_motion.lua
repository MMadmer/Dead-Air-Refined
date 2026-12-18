-- What flickers while the player walks (docs/dead-air/TEST_MATRIX.md): from the save's eye the camera goes forward by
-- the same step every frame, under an open sun and no wind, once for every part of qa_motion_plan, and every frame is
-- kept (r__capture ... cine). tools\qa\motion_flicker.py reads them: the frames where a part left the last one's line.
--   qa_motion_plan = "base;nort|r__rt_shadows 0;notree|r__rt_shadows 1|r__dbg_trees 512"   label and console commands,
--     split by "|"; the last part is the reference, without what is tested
--   qa_motion_step = 0.05    metres a frame
--   qa_motion_frames = 24    the frames of the walk that are kept, 24 at least (the capture's shortest)
--   qa_motion_from = 0       metres ahead of the eye the walk starts at
--   qa_motion_cmd = "r__dbg_grass_eye"   the camera stands and this takes the metres instead: what of the grass steps
--     in or out on the way, and nothing else (tools\qa\grass_pops.py reads the frames)
--   qa_motion_turn = 4       degrees the view turns by every frame on top of it
--   qa_motion_hour = 13
--   qa_motion_eye = "x,y,z", qa_motion_aim = "heading,pitch"   instead of the save's
--
--   tools\qa\Run-WaterQa.ps1 -Name motion -Scenario shadow_motion -Save trees -KeepShaderCache -ExtraArgs "-r6 -always_active"
local stage, t0, f0, frames, moved = "start", 0, 0, 0, 0
local eye, dir0, pitch = nil, nil, -0.2
local plan, step = {}, 0
local kept = math.max(qa_motion_frames or 24, 24)

local function cmd(s) get_console():execute(s) end
local function say(s) printf(s) cmd("flush") end

local function numbers(text)
	local t = {}
	for x in string.gmatch(text or "", "[^,]+") do t[#t + 1] = tonumber(x) end
	return t
end

local function place(n)
	local fwd = n * (qa_motion_step or 0.05)
	local flat = vector():set(dir0.x, 0, dir0.z):normalize()
	fwd = fwd + (qa_motion_from or 0)
	if qa_motion_cmd then
		cmd(string.format("%s %.4f", qa_motion_cmd, fwd))
		fwd = 0
	end
	level.set_cam_custom_position_direction(vector():set(eye.x + flat.x * fwd, eye.y, eye.z + flat.z * fwd),
		vector():set(dir0:getH() + math.rad(n * (qa_motion_turn or 0)), pitch, 0), 0, false, false)
end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 120 then return end
	local now = time_global()
	local function go(s) stage, t0, f0 = s, now, frames end

	if stage == "start" then
		local h, m = level.get_time_hours(), level.get_time_minutes()
		local delta = (((qa_motion_hour or 13) - h) * 60 - m + 24 * 60) % (24 * 60)
		level.change_game_time(0, math.floor(delta / 60), delta % 60)
		level.set_weather(qa_water_weather or "af3_slight_clear_steady_3", true)
		cmd("qa_climate_force clear_steady 0 20")
		level.set_time_factor(0.0001)
		cmd("g_god on")
		cmd("hud_weapon 0")
		cmd("hud_draw off")
		cmd("wind_force 0")
		cmd("r__clouds_cover 0")
		eye, dir0 = vector():set(device().cam_pos), vector():set(device().cam_dir)
		local e, a = numbers(qa_motion_eye), numbers(qa_motion_aim)
		if #e == 3 then eye = vector():set(e[1], e[2], e[3]) end
		if #a == 2 then
			dir0, pitch = vector():setHP(a[1], 0), a[2]
		end
		for item in string.gmatch(qa_motion_plan or "base", "[^;]+") do
			local s = { cmds = {} }
			for part in string.gmatch(item, "[^|]+") do
				if not s.label then s.label = part else s.cmds[#s.cmds + 1] = part end
			end
			plan[#plan + 1] = s
		end
		go("sky")
	elseif stage == "sky" and now - t0 > 1000 then
		local wm = level_weathers and level_weathers.get_weather_manager and level_weathers.get_weather_manager()
		if wm and wm.select_weather then
			wm.climate_level_set, wm.climate_cycle = nil, nil
			wm:select_weather(true)
		end
		place(0)
		go("sun")
	elseif stage == "sun" and now - t0 > 3000 then
		go("next")
	elseif stage == "next" then
		step = step + 1
		local s = plan[step]
		if not s then
			level.remove_cam_custom_position_direction()
			go("done")
			return
		end
		for _, x in ipairs(s.cmds) do cmd(x) end
		place(0)
		go("settle")
	elseif stage == "settle" and frames - f0 > 40 then
		moved = 0
		say("[qa] motion part " .. plan[step].label)
		go("walk")
	elseif stage == "walk" then
		moved = moved + 1
		place(moved)
		if moved == 10 then cmd(string.format("r__capture %.4f 24 cine", kept / 24)) end
		if moved > 16 + kept then go("next") end
	elseif stage == "done" and now - t0 > 2000 then
		say("DA_WATER_PROBE_DONE")
		stage = "end"
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

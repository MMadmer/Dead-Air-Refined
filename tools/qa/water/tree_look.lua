-- The trees' crowns at distance (docs/dead-air/TREES.md, "Drawing"): from the save's eye the camera moves along its view
-- (flat, a little over the eye's height) and takes a shot per step of qa_tree_plan. A step is "<metres forward>" and
-- then console commands, split by "|" ("-20" backs off, "20|r__trees_st_lod 2" forces the models' third level there);
-- every step starts from the levels and the antialiasing the save had. Each step settles, then "[qa] tree begin <n>" ...
-- "[qa] tree shot <n> <step>" brackets the r__gpu_log lines that average it; r__trees_stats and the shot follow. A pinned July noon in clear weather, no wind.
--   qa_tree_plan = "0;10;20;30;20|r__trees_st_lod 1;20|r__trees_st_lod 2;20|r__trees_st_lod 3"
-- A step "@<x>,<y>,<z>,<metres>,<side>,<up>,<at>" stands at a plant instead: the eye that far from the place (a probe's:
-- its foot) to its side (radians round it), <up> metres up (1.6), looking <at> metres over the foot (1.2).
--   qa_tree_up = 0.3   metres over the eye's height
--   qa_tree_measure = 4000   milliseconds a step is measured for (2000); "[qa] tree fps <n> <ms> <fps>" is its wall clock
--   qa_tree_level = "l10_red_forest"   the level to look at instead of the save's (give the eye with it)
--   qa_tree_eye = "x,y,z"   the eye in world metres instead of the save's (a trunk or a fork framed close)
--   qa_tree_aim = "heading,pitch"   the view's heading and pitch in radians instead of the save's (pitch -0.03)
-- The run logs its eye and heading ("[qa] tree eye x,y,z heading h") and each shot the ten trees nearest the camera
-- (r__trees_probe: species, place, height), to aim the next run.
--
--   tools\qa\Run-WaterQa.ps1 -Name tree-look -Scenario tree_look -Save trees -KeepShaderCache -Seconds 120
local c = get_console()
local stage, t0, frames, frames0 = "start", 0, 0, 0
local eye, dir0, aa0, aim
local plan, step, shots = {}, 0, 0

local function cmd(s) c:execute(s) end
local function say(s) printf(s) cmd("flush") end

local function to_hour(hour)
	local h, m = level.get_time_hours(), level.get_time_minutes()
	local delta = ((hour - h) * 60 - m + 24 * 60) % (24 * 60)
	level.change_game_time(0, math.floor(delta / 60), delta % 60)
end

local function place(fwd)
	local flat = vector():set(dir0.x, 0, dir0.z):normalize()
	local pos = vector():set(eye.x + flat.x * fwd, eye.y + (qa_tree_up or 0.3), eye.z + flat.z * fwd)
	level.set_cam_custom_position_direction(pos, vector():set(aim and aim[1] or dir0:getH(), aim and aim[2] or -0.03, 0), 0, false,
		false)
end

-- The eye at a tree: its foot's place, the distance, the side.
local function stand_at(t)
	local a = t[5] or 0
	local up, at = t[6] or 1.6, t[7] or 1.2
	local pos = vector():set(t[1] + math.sin(a) * t[4], t[2] + up, t[3] + math.cos(a) * t[4])
	local to = vector():set(t[1] - pos.x, at - up, t[3] - pos.z):normalize()
	level.set_cam_custom_position_direction(pos, vector():set(to:getH(), to:getP(), 0), 0, false, false)
end

local function numbers(text)
	local t = {}
	for x in string.gmatch(text or "", "[^,]+") do t[#t + 1] = tonumber(x) end
	return t
end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 120 then return end
	local now = time_global()
	local function go(s) stage, t0 = s, now end

	if stage == "start" and qa_tree_level and level.name() ~= qa_tree_level then
		say("[qa] tree jump from " .. level.name() .. " to " .. qa_tree_level)
		stage = "jump"
		game.jump_to_level(qa_tree_level)
	elseif stage == "start" then
		-- The hour first: a jump of the clock lets the weather manager pick a weather of its own.
		to_hour(13)
		level.set_weather(qa_water_weather or "af3_slight_clear_steady_3", true)
		cmd("qa_climate_force clear_steady 0 20")
		level.set_time_factor(0.0001)
		cmd("g_god on")
		cmd("hud_weapon 0")
		cmd("r__season july")
		cmd("wind_force 0")
		eye = vector():set(device().cam_pos)
		dir0 = vector():set(device().cam_dir)
		local e = numbers(qa_tree_eye)
		if #e == 3 then eye = vector():set(e[1], e[2], e[3]) end
		local a = numbers(qa_tree_aim)
		if #a == 2 then
			aim = a
			dir0 = vector():setHP(a[1], 0)
		end
		say(string.format("[qa] tree eye %.2f,%.2f,%.2f heading %.3f", eye.x, eye.y, eye.z, dir0:getH()))
		aa0 = c:get_token("r__aa")
		cmd("r__gpu_log 30")
		for item in string.gmatch(qa_tree_plan or "0;10;20;30;20|r__trees_st_lod 1;20|r__trees_st_lod 2;20|r__trees_st_lod 3", "[^;]+") do
			local s = { cmds = {}, label = item }
			for part in string.gmatch(item, "[^|]+") do
				if part:sub(1, 1) == "@" then s.tree = numbers(part:sub(2)) s.fwd = 0
				elseif not s.fwd then s.fwd = tonumber(part) or 0 else s.cmds[#s.cmds + 1] = part end
			end
			plan[#plan + 1] = s
		end
		say("[qa] tree level " .. level.name() .. " renderer " .. c:get_string("renderer") .. " preset " ..
			c:get_token("_preset") .. " aa " .. aa0)
		go("sky")
	elseif stage == "sky" and now - t0 > 1000 then
		-- The climate has taken the forced sky in by now. The weather manager takes a new sky in over game time, and
		-- the clock stands still here: make it choose again as on a level's first frame, which cuts the sky over at once.
		local wm = level_weathers and level_weathers.get_weather_manager and level_weathers.get_weather_manager()
		if wm and wm.select_weather then
			wm.climate_level_set = nil
			wm.climate_cycle = nil
			wm:select_weather(true)
		end
		say("[qa] tree sky " .. tostring(level.climate_sky and level.climate_sky()) .. " weather " .. tostring(level.get_weather()))
		go("next")
	elseif stage == "next" then
		step = step + 1
		local s = plan[step]
		if not s then
			go("done")
			return
		end
		cmd("r__trees_st_lod -1")
		cmd("r__aa " .. aa0)
		for _, x in ipairs(s.cmds) do cmd(x) end
		if s.tree then stand_at(s.tree) else place(s.fwd) end
		go("settle")
	elseif stage == "settle" and now - t0 > 3000 then
		say(string.format("[qa] tree begin %02d", shots + 1))
		frames0 = frames
		go("measure")
	elseif stage == "measure" and now - t0 > (qa_tree_measure or 2000) then
		shots = shots + 1
		-- The frame rate on the wall clock (run with -always_active: a window out of focus is throttled).
		say(string.format("[qa] tree fps %02d %.2f ms %.1f", shots, (now - t0) / (frames - frames0), (frames - frames0) * 1000 / (now - t0)))
		say(string.format("[qa] tree shot %02d %s", shots, plan[step].label))
		cmd("r__trees_stats")
		cmd("r__trees_probe")
		cmd("r__screenshot_every 1")
		go("shot")
	elseif stage == "shot" then
		cmd("r__screenshot_every 0")
		if now - t0 > 1100 then go("next") end
	elseif stage == "done" then
		cmd("r__trees_st_lod -1")
		cmd("r__aa " .. aa0)
		cmd("r__gpu_log 0")
		level.remove_cam_custom_position_direction()
		say("[qa] tree DONE")
		say("DA_WATER_PROBE_DONE")
		stage = "end"
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

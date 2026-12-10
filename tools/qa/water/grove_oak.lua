-- A grown tree (docs/dead-air/TREES.md, "Grown trees") looked at from a walk up to it: without qa_oak one shot from
-- the save's eye (the log says where the grown trees stand: "[trees] grown tree <file> stands at x y z"); with it the
-- camera stands off the tree at each step of qa_oak_plan and looks at the tree. A step is "<metres off the trunk>,<metres
-- up the tree the camera looks at>[,<azimuth in degrees>]" (without an azimuth, towards the save's eye) and then console
-- commands, split by "|"; each step settles, logs "[qa] oak shot <n> <step>" with r__trees_stats and takes a shot. A
-- pinned July noon in clear weather, no wind.
--   qa_oak = { 12.3, 45.6, -78.9 }   the tree's base (the log's numbers)
--   qa_oak_plan = "16,7,0;16,7,90;16,7,180;16,7,270;4,4;16,7,0|r__season october"
--
--   tools\qa\Run-WaterQa.ps1 -Name grove-oak -Scenario grove_oak -Save tree165 -Weather af3_bright_clear_steady_3 `
--       -KeepShaderCache -Seconds 150 -Globals "qa_oak = { 12.3, 45.6, -78.9 }"
local c = get_console()
local stage, t0, frames = "start", 0, 0
local eye
local plan, step, shots = {}, 0, 0

local function cmd(s) c:execute(s) end
local function say(s) printf(s) cmd("flush") end

local function to_hour(hour)
	local h, m = level.get_time_hours(), level.get_time_minutes()
	local delta = ((hour - h) * 60 - m + 24 * 60) % (24 * 60)
	level.change_game_time(0, math.floor(delta / 60), delta % 60)
end

local function place(off, look_up, azimuth)
	local base = vector():set(qa_oak[1], qa_oak[2], qa_oak[3])
	local away = vector():set(eye.x - base.x, 0, eye.z - base.z)
	if azimuth then away = vector():set(math.sin(math.rad(azimuth)), 0, math.cos(math.rad(azimuth))) end
	if away:magnitude() < 0.1 then away = vector():set(1, 0, 0) end
	away:normalize()
	local pos = vector():set(base.x + away.x * off, base.y + 1.7, base.z + away.z * off)
	local d = vector():set(base.x - pos.x, base.y + look_up - pos.y, base.z - pos.z)
	level.set_cam_custom_position_direction(pos, vector():set(d:getH(), d:getP(), 0), 0, false, false)
end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 120 then return end
	local now = time_global()
	local function go(s) stage, t0 = s, now end

	if stage == "start" then
		level.set_weather(qa_water_weather or "af3_slight_clear_steady_3", true)
		cmd("qa_climate_force clear_steady 0 20")
		level.set_time_factor(0.0001)
		cmd("g_god on")
		cmd("hud_weapon 0")
		cmd("r__season july")
		cmd("wind_force 0")
		to_hour(13)
		eye = vector():set(device().cam_pos)
		say("[qa] oak level " .. level.name() .. " renderer " .. c:get_string("renderer") .. " eye " ..
			string.format("%.1f %.1f %.1f", eye.x, eye.y, eye.z))
		if qa_oak then
			for item in string.gmatch(qa_oak_plan or "16,7,0;16,7,90;16,7,180;16,7,270;4,4;16,7,0|r__season october", "[^;]+") do
				local s = { cmds = {}, label = item }
				for part in string.gmatch(item, "[^|]+") do
					if not s.off then
						local a, b, z = string.match(part, "([^,]+),([^,]+),?([^,]*)")
						s.off, s.up, s.az = tonumber(a) or 15, tonumber(b) or 6, tonumber(z)
					else
						s.cmds[#s.cmds + 1] = part
					end
				end
				plan[#plan + 1] = s
			end
		else
			plan[1] = { label = "eye", cmds = {} }
		end
		go("next")
	elseif stage == "next" then
		step = step + 1
		local s = plan[step]
		if not s then
			go("done")
			return
		end
		for _, x in ipairs(s.cmds) do cmd(x) end
		if s.off then place(s.off, s.up, s.az) end
		say(string.format("[qa] oak time %02d:%02d weather %s", level.get_time_hours(), level.get_time_minutes(),
			tostring(level.get_weather())))
		go("settle")
	elseif stage == "settle" and now - t0 > 4000 then
		shots = shots + 1
		say(string.format("[qa] oak shot %02d %s", shots, plan[step].label))
		cmd("r__trees_stats")
		cmd("r__screenshot_every 1")
		go("shot")
	elseif stage == "shot" then
		cmd("r__screenshot_every 0")
		if now - t0 > 1100 then go("next") end
	elseif stage == "done" then
		cmd("r__season july")
		level.remove_cam_custom_position_direction()
		say("[qa] oak DONE")
		say("DA_WATER_PROBE_DONE")
		stage = "end"
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

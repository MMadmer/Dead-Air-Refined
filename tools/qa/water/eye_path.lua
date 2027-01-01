-- The eye along a path, with pictures of the frames it passes: what is hidden wrongly shows in the frames of a movement and
-- not in a still one. A pinned noon in clear weather, no wind.
--   qa_path_level = "new_military"   the level to look at instead of the save's
--   qa_path = "x,y,z,heading,pitch,ms; ..."   the points in world metres and radians, and how long the way to each lasts
--   qa_path_every = 3   a picture of every so many frames
--   qa_path_runs = "r__clusters 1;r__clusters 0"   the path is run once after each of these; "|" splits commands
-- "[qa] path run <n> <commands>" opens a run and "[qa] path <n> <frame> x,y,z h,p" names the eye of a frame.
local c = get_console()
local stage, t0, frames, run = "start", 0, 0, 0
local points, runs = {}, {}

local function cmd(s) c:execute(s) end
local function say(s) printf(s) cmd("flush") end

local function split(text, by)
	local t = {}
	for x in string.gmatch(text or "", "[^" .. by .. "]+") do t[#t + 1] = x end
	return t
end

local function look(p)
	level.set_cam_custom_position_direction(vector():set(p[1], p[2], p[3]), vector():set(p[4], p[5], 0), 0, false, false)
end

-- Where the eye is `ms` after the path began; nil past its end.
local function at(ms)
	for i = 2, #points do
		local a, b = points[i - 1], points[i]
		if ms < b[6] then
			local k, p = ms / b[6], {}
			for j = 1, 5 do p[j] = a[j] + (b[j] - a[j]) * k end
			return p
		end
		ms = ms - b[6]
	end
end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 120 then return end
	local now = time_global()
	local function go(s) stage, t0 = s, now end

	if stage == "start" and qa_path_level and level.name() ~= qa_path_level then
		stage = "jump"
		game.jump_to_level(qa_path_level)
	elseif stage == "start" then
		level.change_game_time(0, (13 - level.get_time_hours()) % 24, 0)
		level.set_weather("af3_slight_clear_steady_3", true)
		level.set_time_factor(0.0001)
		cmd("g_god on")
		cmd("hud_weapon 0")
		cmd("wind_force 0")
		for _, text in ipairs(split(qa_path, ";")) do
			local p = {}
			for _, x in ipairs(split(text, ",")) do p[#p + 1] = tonumber(x) end
			points[#points + 1] = p
		end
		runs = split(qa_path_runs or "r__clusters 1", ";")
		look(points[1])
		go("next")
	elseif stage == "next" and now - t0 > 1000 then
		run = run + 1
		if not runs[run] then
			go("done")
			return
		end
		for _, x in ipairs(split(runs[run], "|")) do cmd(x) end
		look(points[1])
		say("[qa] path run " .. run .. " " .. runs[run])
		go("settle")
	elseif stage == "settle" and now - t0 > 3000 then
		cmd("r__screenshot_every " .. (qa_path_every or 3))
		go("walk")
	elseif stage == "walk" then
		local p = at(now - t0)
		if p then
			look(p)
			printf(string.format("[qa] path %d %d %.2f,%.2f,%.2f %.2f,%.2f", run, device().frame, unpack(p)))
		else
			cmd("r__screenshot_every 0")
			go("next")
		end
	elseif stage == "done" then
		level.remove_cam_custom_position_direction()
		say("DA_WATER_PROBE_DONE")
		stage = "over"
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

-- The bushes under what touches them (docs/dead-air/SHRUBS.md, "Bends"): the camera stands at a bush in still air and
-- takes a shot per state - still, the actor standing in its side (the real trampling of Actor.cpp), the actor gone, a
-- blast beside it at two ages, and still once more. Compared with the first, the shots show which parts bent and that all
-- of them came back. A pinned July noon in clear weather, no wind.
--   qa_touch_bush = "x,y,z"       the bush's foot (r__trees_probe bushes)
--   qa_touch_view = "4,0.5"       the camera's distance (m) and side (radians round the bush)
--   qa_touch_season = "july"
--
--   tools\qa\Run-WaterQa.ps1 -Name shrub-touch -Scenario shrub_touch -Save trees -KeepShaderCache -Seconds 110 `
--       -Globals 'qa_touch_bush = "-233.3,-20.9,-149.8"'
local stage, t0, frames = "start", 0, 0
local env, bush, home, side, step, shots = nil, nil, nil, 0, 0, 0

local function cmd(s) get_console():execute(s) end
local function say(s) printf(s) cmd("flush") end

local function numbers(text)
	local t = {}
	for x in string.gmatch(text, "[^,]+") do t[#t + 1] = tonumber(x) end
	return t
end

local function blast() env:wind_blast(vector():set(bush.x + 1.5, bush.y + 0.3, bush.z), 4, 1.15) end

-- A state: what makes it and how long after that its shot is taken (ms).
local plan = {
	{ "still", function() end, 2500 },
	{ "walker", function() db.actor:set_actor_position(vector():set(bush.x + 0.45 * math.cos(side), bush.y + 0.1, bush.z - 0.45 * math.sin(side))) end, 1500 },
	{ "left", function() db.actor:set_actor_position(home) end, 4000 },
	{ "blast_250", blast, 250 },
	{ "calm", function() end, 4000 },
	{ "blast_600", blast, 600 },
	{ "still_again", function() end, 5000 },
}

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 120 then return end
	local now = time_global()
	local function go(s) stage, t0 = s, now end

	if stage == "start" then
		level.change_game_time(0, (13 - level.get_time_hours() + 24) % 24, 0)
		level.set_weather("af3_slight_clear_steady_3", true)
		cmd("qa_climate_force clear_steady 0 20")
		level.set_time_factor(0.0001)
		cmd("g_god on")
		cmd("hud_weapon 0")
		cmd("r__season " .. (qa_touch_season or "july"))
		cmd("wind_force 0")
		env = level.environment()
		home = vector():set(db.actor:position())
		local b, v = numbers(qa_touch_bush), numbers(qa_touch_view or "4,0.5")
		bush = vector():set(b[1], b[2], b[3])
		side = v[2]
		local pos = vector():set(bush.x + math.sin(v[2]) * v[1], bush.y + 1.5, bush.z + math.cos(v[2]) * v[1])
		local to = vector():set(bush.x - pos.x, 0, bush.z - pos.z):normalize()
		level.set_cam_custom_position_direction(pos, vector():set(to:getH(), -0.1, 0), 0, false, false)
		go("next")
	elseif stage == "next" and now - t0 > (step == 0 and 5000 or 1200) then
		step = step + 1
		if not plan[step] then
			go("done")
			return
		end
		plan[step][2]()
		go("wait")
	elseif stage == "wait" and now - t0 > plan[step][3] then
		shots = shots + 1
		local p = db.actor:position()
		say(string.format("[qa] touch shot %02d %s, the actor at %.1f %.1f %.1f, %.2f m from the bush", shots, plan[step][1], p.x, p.y, p.z, p:distance_to(bush)))
		cmd("r__trees_stats")
		cmd("r__screenshot_every 1")
		go("shot")
	elseif stage == "shot" then
		cmd("r__screenshot_every 0")
		go("next")
	elseif stage == "done" then
		level.remove_cam_custom_position_direction()
		say("[qa] touch DONE")
		say("DA_WATER_PROBE_DONE")
		stage = "end"
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

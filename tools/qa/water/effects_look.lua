-- What the anomalies show at rest: every effect a zone's section names under qa_effects_key, one after another five
-- metres before the camera, each pictured just before it begins and two seconds after. An effect that ended by itself,
-- or was never drawn, leaves two equal pictures: what differs is the check. "[qa] SHOT nn <effect>" names the second one.
--   qa_effects_key = "idle_particles"    or blowout_particles, entrance_big_particles, ...
--   qa_effects_ms = 2000                 how long an effect plays before its picture
--   qa_effects_hour = 20
--
--   tools\qa\Run-WaterQa.ps1 -Name effects -Scenario effects_look -Save qa_pedro -Seconds 230
local stage, t0, frames, shot_frame = "start", 0, 0, -1
local names, at, played, place = {}, 0

local function cmd(s) get_console():execute(s) end
local function say(s) printf("%s", s) cmd("flush") end

local function find_names()
	local seen, key = {}, qa_effects_key or "idle_particles"
	system_ini():section_for_each(function(section)
		if not system_ini():line_exist(section, key) then return end
		local name = system_ini():r_string(section, key)
		if name and name ~= "" and not seen[name] then
			seen[name] = true
			names[#names + 1] = name
		end
	end)
	table.sort(names)
end

local on_update
function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if shot_frame >= 0 and frames > shot_frame then
		cmd("r__screenshot_every 0")
		shot_frame = -1
	end
	if frames < 120 then return end
	local now = time_global()

	if stage == "start" then
		cmd("g_god on")
		cmd("hud_draw 0")
		level.change_game_time(0, ((qa_effects_hour or 20) - level.get_time_hours()) % 24, 0)
		level.set_weather("af3_slight_clear_steady_3", true)
		find_names()
		local eye = vector():set(device().cam_pos)
		local dir = vector():set(device().cam_dir)
		dir.y = 0
		dir:normalize()
		level.set_cam_custom_position_direction(eye, vector():set(dir:getH(), -0.1, 0), 0, false, false)
		place = vector():set(eye):mad(dir, 5)
		place.y = place.y - 1.2
		say("[qa] effects " .. #names)
		stage, t0 = "next", now
	elseif stage == "next" and now - t0 > 1500 then
		at = at + 1
		if at > #names then
			say("[qa] effects DONE")
			printf("DA_WATER_PROBE_DONE")
			cmd("flush")
			UnregisterScriptCallback("actor_on_update", on_update)
			return
		end
		cmd("r__screenshot_every 1")
		shot_frame = frames
		stage = "before"
	elseif stage == "before" and shot_frame < 0 then
		played = particles_object(names[at])
		played:play_at_pos(place)
		stage, t0 = "playing", now
	elseif stage == "playing" and now - t0 > (qa_effects_ms or 2000) then
		say(string.format("[qa] SHOT %02d %s %s %s", at, names[at], played:looped() and "looped" or "once",
			played:playing() and "playing" or "over"))
		cmd("r__screenshot_every 1")
		shot_frame = frames
		stage = "shot"
	elseif stage == "shot" and shot_frame < 0 then
		played:stop()
		played = nil
		stage, t0 = "next", now
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

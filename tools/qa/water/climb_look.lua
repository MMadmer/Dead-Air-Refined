-- The climb over a ledge and the run after it. Around the save's place the scenario looks for a ledge the climb takes,
-- climbs it, then runs and jumps on. The hands' places are told all along each climb; a picture is taken once a climb, a
-- step further each time (the game names a picture by its second). The lines of "[qa] move" say the state the body is
-- animated by.
--   qa_from = "x,y,z"     (the middle of the search, the save's place without it)
--   qa_climbs = 4         (how many ledges)
--
--   tools\qa\Run-WaterQa.ps1 -Name climb -Scenario climb_look -Save "admin - quicksave6" -KeepShaderCache -Seconds 90
local c = get_console()
local stage, t0, frames, tries, shots, climbs = "start", 0, 0, 0, 0, 0
local middle, spots = nil, {}
local ledge = demonized_ledge_grabbing
local states = { "mcFall", "mcJump", "mcLanding", "mcLanding2", "mcSprint", "mcAnyMove", "mcCrouch", "mcClimb" }
local last = ""

local function cmd(s) c:execute(s) end
local function say(s) printf(s) cmd("flush") end
local function key(name, on)
	if on then level.press_action(level.action_id(name)) else level.release_action(level.action_id(name)) end
end

local function trace(where)
	local line = ""
	for _, name in ipairs(states) do
		if IsMoveState(name) then line = line .. " " .. name end
	end
	if line ~= last then
		last = line
		say(string.format("[qa] move %s %d ms:%s", where, time_global() - t0, line))
	end
end

local function shot(name)
	shots = shots + 1
	say(string.format("[qa] shot %02d %s", shots, name))
	cmd("screenshot climb_" .. string.format("%02d_%s", shots, name))
end

-- What the level's faces answer to a ray, in metres; far beyond the range if nothing.
local function free(from, dir, range)
	local ray = demonized_geometry_ray.geometry_ray({ ray_range = range, flags = 2, ignore_object = db.actor })
	local met = ray:get(from, dir)
	return met.success and met.distance or 1000, met
end

-- Rings of level vertices round the middle, sixteen looks at each: a wall ahead with nothing over it is worth a try.
local function gather()
	for ring = 0, 30 do
		for turn = 0, 11 do
			local a = turn * 0.5236 + ring * 0.3
			local at = vector():set(middle.x + math.cos(a) * ring * 2, middle.y, middle.z + math.sin(a) * ring * 2)
			local pos = level.vertex_position(level.vertex_id(at))
			if pos:distance_to(at) < 5 then
				for look = 0, 15 do
					local h = look * 0.3927
					local dir = vector():setHP(h, 0)
					local wall = free(vector():set(pos.x, pos.y + 1.0, pos.z), dir, 4)
					local over = free(vector():set(pos.x, pos.y + 2.3, pos.z), dir, 6)
					if wall < 4 and over > wall + 1.2 then
						local stand = vector():mad(pos, dir, math.max(wall - 0.7, 0))
						spots[#spots + 1] = { stand, h }
					end
				end
			end
		end
	end
	say("[qa] climb looks at " .. #spots .. " places")
end

local due = { 0.05, 0.15, 0.3, 0.45, 0.6, 0.75, 0.9 }
local taken = 0

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 90 then return end
	local now = time_global()
	local function go(s) stage, t0 = s, now end

	if stage == "start" then
		cmd("g_god on")
		cmd("hud_draw 1")
		db.actor:activate_slot(0)
		middle = vector():set(db.actor:position())
		if qa_from then
			local x, y, z = string.match(qa_from, "([^,]+),([^,]+),([^,]+)")
			middle:set(tonumber(x), tonumber(y), tonumber(z))
		end
		gather()
		go("search")
	elseif stage == "search" then
		tries = tries + 1
		local spot = spots[tries]
		if not spot then
			say("[qa] climb found no ledge")
			go("done")
			return
		end
		db.actor:set_actor_position(spot[1])
		db.actor:set_actor_direction(-spot[2])
		go("look")
	elseif stage == "look" then
		if now - t0 < 90 then return end
		if ledge.probe_now() then
			local p = db.actor:position()
			say(string.format("[qa] climb ledge after %d looks from %.1f,%.1f,%.1f", tries, p.x, p.y, p.z))
			db.actor.power = 1
			go("rest")
		else
			go("search")
		end
	elseif stage == "rest" and now - t0 > 700 then
		ledge.probe_now()
		say("[qa] climb started " .. tostring(ledge.tryToClimb(true)))
		taken = 0
		go("climb")
	elseif stage == "climb" then
		trace("climb")
		local k = (now - t0) / 1700
		if taken < #due and k > due[taken + 1] then
			taken = taken + 1
			if taken == 2 + climbs % 4 then shot("k" .. taken) end
			cmd("qa_hands_state")
		end
		if now - t0 > 2600 then go("run") key("forward", true) key("sprint_toggle", true) end
	elseif stage == "run" then
		trace("run")
		if now - t0 > 1200 then
			key("jump", true)
			go("jump")
		end
	elseif stage == "jump" then
		trace("jump")
		if now - t0 > 150 then key("jump", false) end
		if now - t0 > 2000 then
			key("forward", false)
			key("sprint_toggle", false)
			climbs = climbs + 1
			if climbs < (qa_climbs or 4) then tries = tries + 8 go("search") else go("done") end
		end
	elseif stage == "done" then
		say("DA_WATER_PROBE_DONE")
		stage = "end"
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

-- The parkour on the obstacles of a level: he is put on the ground at a place with a look, comes to the obstacle as told and
-- presses the jump key; pictures are taken along the motion, and the log says where he went.
--
--   qa_pk_at = "name,x,near y,z,heading,way; ..."   heading in degrees, 0 looks along z, 90 along x; way:
--                stand   the key from the spot                 walk, run   comes with the key pressed at the distance qa_pk_near
--                hold    a jump with the key held until taken  slide       a sprint and a crouch
--                step    walks on without the key              climb, off  up stairs or a ladder from the spot; off: the
--                                                                          key once he is a metre up
--   qa_pk_near = 1.6      metres before the obstacle the key is pressed at on the way, measured from qa_pk_run of way
--   qa_pk_run = 4         metres he starts before the place
--   qa_pk_shots = 5       pictures of a motion
--   qa_pk_every = 220     milliseconds between them
--   qa_pk_slow = 0.12     the time runs so slowly while they are taken
--   qa_pk_view = 1|2      1: his own eyes, 2: from behind (the body and the shadow)
--   qa_pk_slot = 0        what he has in his hands
--   qa_pk_god = 1         0: he is mortal and pays with his stamina
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name parkour -Scenario parkour -WindowShots -Globals 'qa_pk_at = "..."'
local stage, t0, frames, spot, shots, spots = "boot", 0, 0, 0, 0, {}
local from_the_spot = { stand = true, hold = true, climb = true, off = true }
local pressed, from, top, begun, last
local function cmd(s) get_console():execute(s) end
local function say(s) printf(s) cmd("flush") end
local function ground(x, y, z)
	local v = level.vertex_position(level.vertex_id(vector():set(x, y, z)))
	return math.abs(v.y - y) < 1.2 and v.y or y
end
-- A key is pressed once and held every frame until it is let go of.
local down = {}
local function press(k) level.press_action(k) down[k] = true end
local function release()
	for k in pairs(down) do level.release_action(k) end
	down = {}
end
local function place()
	local s = spots[spot]
	local h = math.rad(s.heading)
	local back = from_the_spot[s.way] and 0 or (qa_pk_run or 4)
	local x, z = s.x - math.sin(h) * back, s.z - math.cos(h) * back
	db.actor:set_actor_position(vector():set(x, ground(x, s.y, z) + 0.05, z))
	db.actor:set_actor_direction(h, qa_pk_pitch and math.rad(qa_pk_pitch) or 0)
end
local function gone(p)
	local s = spots[spot]
	local h = math.rad(s.heading)
	return (p.x - s.x) * math.sin(h) + (p.z - s.z) * math.cos(h)
end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 60 then return end
	local now = time_global()
	local p = db.actor:position()
	for k in pairs(down) do level.hold_action(k) end
	local function go(s) stage, t0 = s, now end
	if stage == "boot" then
		cmd(qa_pk_god == 0 and "g_god off" or "g_god on")
		cmd("ui_lessons 0")
		cmd("parkour_dbg 1")
		if (qa_pk_view or 1) == 2 then cmd("cam_2") level.press_action(key_bindings.kCAM_2) end
		db.actor:activate_slot(qa_pk_slot or 0)
		say("[qa] level " .. level.name())
		for s in string.gmatch(qa_pk_at, "[^;]+") do
			local f = {}
			for x in string.gmatch(s, "[^,]+") do f[#f + 1] = x:match("^%s*(.-)%s*$") end
			spots[#spots + 1] = { name = f[1], x = tonumber(f[2]), y = tonumber(f[3]), z = tonumber(f[4]), heading = tonumber(f[5]), way = f[6] }
		end
		go("settle")
	elseif stage == "settle" and now - t0 > 4000 then
		go("next")
	elseif stage == "next" then
		spot = spot + 1
		release()
		if not spots[spot] then
			say("DA_WATER_PROBE_DONE")
			go("done")
			return
		end
		place()
		db.actor.power = 1
		go("stand")
	elseif stage == "stand" and now - t0 > 800 then
		local s = spots[spot]
		from, top, begun, shots, pressed = vector():set(p), p.y, false, 0, false
		say(string.format("[qa] %s %s from %.2f %.2f %.2f", s.name, s.way, p.x, p.y, p.z))
		if s.way ~= "stand" and s.way ~= "hold" then
			press(key_bindings.kFWD)
			if s.way == "run" or s.way == "slide" then level.press_action(key_bindings.kSPRINT_TOGGLE) end
		end
		go("come")
	elseif stage == "come" or stage == "move" then
		local s = spots[spot]
		top = math.max(top, p.y)
		if s.way == "off" and now - (told or 0) > 400 then told = now say(string.format("[qa] at %.2f %.2f %.2f climbing %s power %.3f", p.x, p.y, p.z, tostring(db.actor:is_climbing()), db.actor.power)) end
		local by_it = gone(p) > -(from_the_spot[s.way] and 9 or qa_pk_near or 1.6)
		if s.way == "off" then by_it = p.y - from.y > 1 end
		if not pressed and s.way ~= "step" and s.way ~= "climb" and by_it then
			pressed = true
			press(s.way == "slide" and key_bindings.kCROUCH or key_bindings.kJUMP)
			go("move")
		elseif s.way == "step" and stage == "come" and by_it then
			go("move")
		end
		if (db.actor:is_climbing() or (s.way == "slide" and pressed)) and not begun then
			begun = true
			if (qa_pk_shots or 5) > 0 then cmd("time_factor " .. (qa_pk_slow or 0.12)) end
			t0 = now
			say(string.format("[qa] %s takes it at %.2f %.2f %.2f, power %.3f", s.name, p.x, p.y, p.z, db.actor.power))
		end
		if stage == "move" and begun and shots < (qa_pk_shots or 5) and now - t0 > shots * (qa_pk_every or 220) then
			shots = shots + 1
			if shots == (qa_pk_shots or 5) then last = now end
			say(string.format("[qa] SHOT %02d_%s_%s_%d", spot, s.name, s.way, shots))
		end
		if last and now - last > 60 then
			cmd("time_factor 1")
			last = nil
		end
		if now - t0 > (stage == "come" and (s.way == "climb" and 4200 or 3500) or 2100) then
			say(string.format("[qa] %s ends at %.2f %.2f %.2f, gone %.2f up %.2f highest %.2f, %s, power %.3f", s.name, p.x, p.y, p.z,
				from:distance_to(p), p.y - from.y, top - from.y, begun and "taken" or "NOT TAKEN", db.actor.power))
			release()
			go("next")
		end
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

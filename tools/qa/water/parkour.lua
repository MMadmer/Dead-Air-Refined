-- The parkour on the obstacles of a level: he is put on the ground at a place with a look, comes to the obstacle as told and
-- presses the jump key; pictures are taken along the motion, and the log says where he went.
--
--   qa_pk_at = "name,x,near y,z,heading,way; ..."   heading in degrees, 0 looks along z, 90 along x; way:
--                stand   the key from the spot                 walk, run   comes with the key pressed at the distance qa_pk_near
--                hold    a jump with the key held until taken  slide       a sprint and a crouch
--                step    walks on without the key              climb, off  up stairs or a ladder from the spot; off: the
--                                                                          key once he is a metre up
--                drop, roll  falls qa_pk_lift metres, or as many as stand after the way; with the key held in a roll. Mind qa_pk_god = 0
--                "name,here,heading,way" is where the save has him
--   qa_pk_hurt = 1        what a fall took is not given back
--   qa_pk_near = 1.6      metres before the obstacle the key is pressed at on the way, measured from qa_pk_run of way
--   qa_pk_run = 4         metres he starts before the place
--   qa_pk_shots = 5       pictures of a motion; of a fall only when it is given
--   qa_pk_rest = 4000     milliseconds before the first of them and between two falls
--   qa_pk_fall = 2600     milliseconds a fall is watched for
--   qa_pk_every = 220     milliseconds between them
--   qa_pk_slow = 0.12     the time runs so slowly while they are taken; of a roll only when it is given
--   qa_pk_view = 1|2      1: his own eyes, 2: from behind (the body and the shadow)
--   qa_pk_slot = 0        what he has in his hands
--   qa_pk_pitch = 60      degrees he looks down by
--   qa_pk_pace = 1        says how fast he goes from the key on, and whether he sprints
--   qa_pk_neck = 1        says where the neck of his body is from his eye along the motion
--   qa_pk_god = 1         0: he is mortal and pays with his stamina
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name parkour -Scenario parkour -WindowShots -Globals 'qa_pk_at = "..."'
local stage, t0, frames, spot, shots, spots = "boot", 0, 0, 0, 0, {}
local from_the_spot = { stand = true, hold = true, climb = true, off = true, drop = true, roll = true }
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
	local falls = s.way == "drop" or s.way == "roll"
	db.actor:set_actor_position(vector():set(x, ground(x, s.y, z) + (falls and (s.lift or qa_pk_lift) or 0.05), z))
	db.actor:set_actor_direction(h, qa_pk_pitch and math.rad(qa_pk_pitch) or 0)
end
local function gone(p)
	local s = spots[spot]
	local h = math.rad(s.heading)
	return (p.x - s.x) * math.sin(h) + (p.z - s.z) * math.cos(h)
end

-- Metres ahead, to the right and up from the eye, and what of the look he has turned from the way of the spot.
local paced, gone_then
local function neck()
	local h, eye, look = math.rad(spots[spot].heading), device().cam_pos, device().cam_dir
	local v = db.actor:bone_position("bip01_neck"):sub(eye)
	local turn = math.deg(math.atan2(look.x, look.z)) - spots[spot].heading
	return string.format("neck %.2f ahead %.2f right %.2f up, look %.0f aside %.0f up", v.x * math.sin(h) + v.z * math.cos(h),
		v.x * math.cos(h) - v.z * math.sin(h), v.y, (turn + 540) % 360 - 180, math.deg(math.asin(look.y)))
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
		db.actor.health = 1
		if (qa_pk_view or 1) == 2 then cmd("cam_2") level.press_action(key_bindings.kCAM_2) end
		db.actor:activate_slot(qa_pk_slot or 0)
		say(string.format("[qa] level %s, jump_speed %.2f, carries %.1f kg", level.name(), db.actor:get_actor_jump_speed(), db.actor:get_total_weight()))
		for s in string.gmatch(qa_pk_at, "[^;]+") do
			local f = {}
			for x in string.gmatch(s, "[^,]+") do f[#f + 1] = x:match("^%s*(.-)%s*$") end
			if f[2] == "here" then f = { f[1], p.x, p.y, p.z, f[3], f[4], f[5] } end
			spots[#spots + 1] = { name = f[1], x = tonumber(f[2]), y = tonumber(f[3]), z = tonumber(f[4]), heading = tonumber(f[5]), way = f[6], lift = tonumber(f[7]) }
		end
		go("settle")
	elseif stage == "settle" and now - t0 > (qa_pk_rest or 4000) then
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
		local falls = spots[spot].way == "drop" or spots[spot].way == "roll"
		if falls then
			if not qa_pk_hurt then db.actor.health = 1 end
			if spots[spot].way == "roll" then press(key_bindings.kJUMP) end
			shots = 0
		end
		go(falls and "fall" or "stand")
	elseif stage == "fall" and now - t0 <= (qa_pk_fall or 2600) then
		if qa_pk_slow and spots[spot].way == "roll" then cmd("time_factor " .. (p.y - spots[spot].y < 0.3 and qa_pk_slow or 1)) end
		if qa_pk_shots and shots < qa_pk_shots and now - t0 > (shots + 1) * (qa_pk_every or 220) then
			shots = shots + 1
			say(string.format("[qa] %d ms, health %.4f", now - t0, db.actor.health))
			say(string.format("[qa] SHOT %02d_%s_%s_%d", spot, spots[spot].name, spots[spot].way, shots))
		end
		if qa_pk_pace and now - (told or 0) > 150 then
			told = now
			say(string.format("[qa] falls %d ms %.2f up, health %.3f, state %d", now - t0, p.y - spots[spot].y, db.actor.health, db.actor:get_actor_movement_state()))
		end
	elseif stage == "fall" then
		cmd("time_factor 1")
		local s = spots[spot]
		say(string.format("[qa] %s %s ends, health %.3f, carries %.1f kg of %.1f", s.name, s.way, db.actor.health, db.actor:get_total_weight(),
			db.actor:get_actor_max_weight()))
		if not qa_pk_hurt then db.actor.health = 1 end
		go("settle")
	elseif stage == "stand" and now - t0 > 800 then
		local s = spots[spot]
		from, top, begun, shots, pressed = vector():set(p), p.y, false, 0, false
		paced = nil
		say(string.format("[qa] %s %s from %.2f %.2f %.2f%s", s.name, s.way, p.x, p.y, p.z, qa_pk_neck and ", " .. neck() or ""))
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
		if qa_pk_pace and pressed and now - (paced or 0) > 100 then
			local went = paced and from:distance_to(p) - gone_then or 0
			say(string.format("[qa] %s %d ms %.1f m/s, sprints %s, power %.2f, %s", s.name, now - t0, paced and went * 1000 / (now - paced) or 0,
				tostring(bit_and(db.actor:get_actor_movement_state(), 4096) ~= 0), db.actor.power, db.actor:active_item() and "armed" or "empty hands"))
			paced, gone_then = now, from:distance_to(p)
		end
		if qa_pk_neck and begun and now - (told or 0) > 60 then
			told = now
			say(string.format("[qa] %s %d ms %s", s.name, now - t0, neck()))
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

-- Creatures looked at from the side as they walk, fight, leap and die (docs/dead-air/ANIMATIONS.md).
--
--   qa_ps_spawn = "section,count,metres,bearing[,squad]; ..."   what is made around the player; "squad" for a squad's section
--   qa_ps_enemies = "1:2"        the groups of the list that are at war with one another ("0" is the player)
--   qa_ps_follow = "1,3.5,1.3"   the group whose first living one the camera follows, metres aside, height
--   qa_ps_record = "14:4:15"     from the 14th second on 4 seconds at 15 frames a second; several split by ;
--   qa_ps_kill = "20:1"          the followed one of the group 1 is shot dead at the 20th second; several split by ;
--   qa_ps_hits = "4:1:1.5:0.05:30:bip01_spine1"   from the 4th second on all of the group 1 are hit every 1.5 seconds:
--                                the power, the impulse and the bone; their health is kept
--   qa_ps_wound = "5:2"          the first of the group 2 is brought down wounded at the 5th second
--   qa_ps_turns = "1:3:110"      the group 1 stands and is told to look 110 degrees farther round every 3rd second
--   qa_ps_profile = "6:8"        from the 6th second for 8 seconds: the frame time, and how busy every thread is
--   qa_ps_seconds = 40           how long it goes on; the decision trace covers all of it (Read-AiTrace.py poses)
--   qa_ps_cmds = "a|b"           console commands at the start
--   Every hurt of the player is told in the log: "[qa-ps] hurt at".
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name leap -Scenario poses -Save fogqa -Globals '<the above>'
local groups, stage, frames, began, records, kills, follow, profile = {}, "boot", 0, 0, {}, {}, {}, {}

local function cmd(s) get_console():execute(s) end
local function say(...) printf("%s", "[qa-ps] " .. string.format(...)) cmd("flush") end
local function split(text, by)
	local t = {}
	for x in string.gmatch(text or "", "[^" .. by .. "]+") do t[#t + 1] = (x:gsub("^%s+", ""):gsub("%s+$", "")) end
	return t
end
local function numbers(text, by)
	local t = {}
	for _, x in ipairs(split(text, by)) do t[#t + 1] = tonumber(x) end
	return t
end

-- An open vertex of the level at that place about the player.
local function vertex_at(metres, bearing)
	local a, r = db.actor:position(), math.rad(bearing)
	for _, turn in ipairs({ 0, 15, -15, 30, -30, 50, -50, 80, -80 }) do
		local h = r + math.rad(turn)
		local vid = level.vertex_id(vector():set(a.x + math.sin(h) * metres, a.y + 1, a.z + math.cos(h) * metres))
		if vid < 4294967295 and level.valid_vertex_id(vid) then
			local p = level.vertex_position(vid)
			if math.abs(p.y - a.y) < 4 and p:distance_to(a) < metres + 4 then return vid end
		end
	end
	return db.actor:level_vertex_id()
end

local function make(line)
	local words = split(line, ",")
	local vid = vertex_at(tonumber(words[3]), tonumber(words[4]))
	local place, map, ids = level.vertex_position(vid), db.actor:game_vertex_id(), {}
	if words[5] == "squad" then
		local squad = alife():create(words[1], place, vid, map)
		squad:create_npc(nil, place, vid, map)
		for member in squad:squad_members() do
			ids[#ids + 1] = member.id
			SIMBOARD:setup_squad_and_group(alife():object(member.id))
		end
		while #ids > tonumber(words[2]) do squad:remove_npc(table.remove(ids)) end
	else
		for _ = 1, tonumber(words[2]) do ids[#ids + 1] = alife():create(words[1], place, vid, map).id end
	end
	say("made %s: %d at %.1f %.1f %.1f", words[1], #ids, place.x, place.y, place.z)
	return ids
end

local function first_living(group)
	for _, id in ipairs(groups[group] or {}) do
		local o = level.object_by_id(id)
		if o and o:alive() then return o end
	end
	local o = groups[group] and groups[group][1] and level.object_by_id(groups[group][1])
	return o
end

local function at_war()
	for _, pair in ipairs(split(qa_ps_enemies, ";")) do
		local sides = numbers(pair, ":")
		for i = 1, 2 do
			for _, id in ipairs(groups[sides[i]] or {}) do
				local one = level.object_by_id(id)
				local others = sides[3 - i] == 0 and { 0 } or groups[sides[3 - i]] or {}
				for _, other_id in ipairs(others) do
					local other = level.object_by_id(other_id)
					if one and other and one:alive() and one.force_set_goodwill and IsStalker(one) and (other_id == 0 or IsStalker(other)) then
						one:force_set_goodwill(-1000, other)
					end
				end
			end
		end
	end
end

local watched
local function watch()
	local o = first_living(follow[1])
	watched = watched and level.object_by_id(watched) and watched or (o and o:id())
	o = watched and level.object_by_id(watched)
	if not o then return end
	local p, d = o:position(), o:direction()
	local side = vector():set(d.z, 0, -d.x):normalize()
	-- The camera keeps its side of the world and comes after the subject, or its turns would be the camera's.
	follow.side = follow.side or side
	local eye = vector():set(p.x + follow.side.x * follow[2], p.y + follow[3], p.z + follow.side.z * follow[2])
	local look = vector():set(p.x, p.y + 0.9, p.z):sub(eye):normalize()
	level.set_cam_custom_position_direction(eye, vector():set(look:getH(), look:getP(), 0), 0, false, false)
end

-- They stand where they are and look round by a step at a time; every other one with his weapon at the shoulder.
local turned
local function turn(t)
	local told = numbers(qa_ps_turns, ":")
	if not told[1] then return end
	local n = math.floor(t / told[2])
	local h = math.rad(n * told[3])
	for i, id in ipairs(groups[told[1]] or {}) do
		local o = level.object_by_id(id)
		if o and o:alive() then
			local p = o:position()
			state_mgr.set_state(o, i % 2 == 0 and "guard" or "threat", nil, nil,
				{ look_position = vector():set(p.x + math.sin(h) * 20, p.y + 1.5, p.z + math.cos(h) * 20) })
		end
	end
	if n ~= turned then say("looks round at %.1f", t) end
	turned = n
end

-- They are hit in the face, and none of them dies of it.
local hit_next
local function hits(t)
	local told = split(qa_ps_hits, ":")
	if not told[1] or t < (hit_next or tonumber(told[1])) then return end
	hit_next = t + tonumber(told[3])
	for _, id in ipairs(groups[tonumber(told[2])] or {}) do
		local o = level.object_by_id(id)
		if o and o:alive() then
			local h = hit()
			h.type, h.power, h.impulse = hit.fire_wound, tonumber(told[4]), tonumber(told[5])
			h.direction, h.draftsman = vector():set(o:direction()):mul(-1), db.actor
			h:bone(told[6])
			o:hit(h)
			o.health = 1
		end
	end
end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 60 then return end
	local now = time_global()
	if stage == "boot" then
		level.set_time_factor(0.0001)
		if qa_water_weather ~= "" then level.set_weather(qa_water_weather, true) end
		cmd("g_god on")
		cmd("hud_draw off")
		for _, s in ipairs(split(qa_ps_cmds, "|")) do cmd(s) end
		for i, line in ipairs(split(qa_ps_spawn, ";")) do groups[i] = make(line) end
		follow = numbers(qa_ps_follow or "1,3.5,1.3", ",")
		profile = numbers(qa_ps_profile, ":")
		for _, line in ipairs(split(qa_ps_record, ";")) do records[#records + 1] = numbers(line, ":") end
		for _, line in ipairs(split(qa_ps_kill, ";")) do kills[#kills + 1] = numbers(line, ":") end
		cmd(string.format("ai_trace_all %d poses.trace", qa_ps_seconds or 40))
		began, stage = now, "goes"
	elseif stage == "goes" then
		local t = (now - began) / 1000
		if frames % 30 == 0 then at_war() end
		watch()
		turn(t)
		hits(t)
		local wound = numbers(qa_ps_wound, ":")
		if wound[1] and t > wound[1] then
			local o = first_living(wound[2])
			if o then
				o.health = 0.1 - o.health
				say("wounded %s at %.1f", o:section(), t)
			end
			qa_ps_wound = nil
		end
		if profile[1] and t > profile[1] then
			if not profile.frames then
				profile.frames, profile.since = frames, now
				cmd("dar_profile_start 250 all")
			elseif t > profile[1] + profile[2] then
				say("a frame took %.2f ms over %d", (now - profile.since) / (frames - profile.frames), frames - profile.frames)
				cmd("dar_profile_stop 12")
				profile[1] = nil
			end
		end
		if records[1] and t > records[1][1] then
			local r = table.remove(records, 1)
			say("records at %.1f", t)
			cmd(string.format("r__capture %g %g", r[2], r[3]))
		end
		if kills[1] and t > kills[1][1] then
			local o = first_living(table.remove(kills, 1)[2])
			if o then
				watched = o:id()
				local h = hit()
				h.type, h.power, h.impulse = hit.fire_wound, 10, 10
				h.direction, h.draftsman = vector():set(o:direction()):mul(-1), db.actor
				h:bone("bip01_spine1")
				o:hit(h)
				say("shot %s at %.1f", o:section(), t)
			end
		end
		if t > (qa_ps_seconds or 40) + 1.5 then
			say("health %.2f", db.actor.health)
			printf("DA_WATER_PROBE_DONE")
			cmd("flush")
			stage = "done"
		end
	end
end

local function on_hit(_, power, _, who)
	if stage ~= "goes" or power <= 0 then return end
	say("hurt at %.2f by %s, %.2f of him away, power %.2f", (time_global() - began) / 1000, who and who:name() or "?",
		who and who:position():distance_to(db.actor:position()) or 0, power)
end

function on_game_start()
	RegisterScriptCallback("actor_on_hit_callback", on_hit)
	RegisterScriptCallback("actor_on_update", on_update)
end

-- What an alarm costs a frame: some sixty people of one faction stand around one place, then a shot is heard in the
-- middle of them, then a blowout begins and all of them are sent to one shelter in the same frame. Three windows of ten
-- seconds, "calm", "shot" and "blowout", are measured the same way, so the first one is what the others are held to.
--
--   tools\qa\ai\Invoke-AiRun.ps1 -Name mass-alarm -Scenario mass_alarm -Save foliage -Seconds 300
--
--   qa_alarm_people = 60          how many are asked for, in squads of four
--   qa_alarm_ways = false         without the log of the searches, which copies the closed nodes of each of them: the
--                                 longest frame without what the log itself costs
--   qa_alarm_trace = "blowout"    records the first 120 frames of that window into $logs$ (dar_trace), which slows them
--
-- "[qa] alarm window=<name> frames=.. longest=.. p99=.. mean=.. over_33=.. own=.. people=.. moved=.. alarmed=.. surge=.."
-- ends a window. The times are of the wall clock, ms. `own` is what the scenario itself took to raise the alarm and is
-- no part of any frame; `moved` counts those who are over five metres from where the window found them, `alarmed` those
-- who know of a danger or an enemy: an alarm that moves nobody has measured nothing. Below that line stand
--   dar_scheduler    the thinking: the turns of each class, their sum, mean and longest one
--   dar_path_log     the searches for ways: how many, what they took of all threads, how many goals they had
--   dar_hitches      the slow frames and what each of them waited for
-- The searches of the last window stay in $logs$ as path_queries_<level>.bin, which GrizzlyTests nav_bench.replay reads.
--
-- The level has to have a blowout and a smart terrain that shelters from it (Cordon, the save `foliage`, has both).
local WINDOW_MS = 10000
local SETTLE_MS, SETTLE_MOST_MS = 25000, 60000 -- models and textures of the people arrive in the first seconds
local CALM_AGAIN_MS = 45000
local SHELTER_NOT_NEARER = 60

local stage, since, frames = "wait", 0, 0
local place, shelter, spots
local squads, people = {}, {}
local window

local function cmd(s) get_console():execute(s) end
local function say(fmt, ...) printf("%s", "[qa] alarm " .. string.format(fmt, ...)) end
local function go(name, now) stage, since = name, now end

local function finish(verdict)
	stage = "end"
	say("done %s", verdict)
	printf("%s", "DA_WATER_PROBE_DONE")
	cmd("flush")
end

-- level.vertex_id answers 4294967296 where the level has no vertex.
local function vertex_at(vid, deg, d)
	local origin, r = level.vertex_position(vid), math.rad(deg)
	local found = level.vertex_id(vector():set(origin.x + math.sin(r) * d, origin.y + 2, origin.z + math.cos(r) * d))
	if not (found and found < 4294967295 and level.valid_vertex_id(found)) then return nil end
	local p = level.vertex_position(found)
	local dx, dz = p.x - origin.x, p.z - origin.z
	return math.abs(math.sqrt(dx * dx + dz * dz) - d) < 3 and math.abs(p.y - origin.y) < 6 and found or nil
end

local function find_spots(around)
	local found = {}
	for d = 8, 28, 4 do
		for deg = d * 5, d * 5 + 320, 40 do
			found[#found + 1] = vertex_at(around, deg, d)
		end
	end
	return found
end

-- The nearest smart terrain of the level people hide in from a blowout, but not the place itself.
local function find_shelter()
	local here, graph, best, nearest = alife():level_id(), game_graph(), nil, nil
	for _, smart in pairs(SIMBOARD.smarts_by_names) do
		if smart.props and (tonumber(smart.props.surge) or 0) > 0 and graph:vertex(smart.m_game_vertex_id):level_id() == here then
			local d = smart.position:distance_to(place)
			if d >= SHELTER_NOT_NEARER and (not nearest or d < nearest) then best, nearest = smart, d end
		end
	end
	return best, nearest
end

local function member_ids(sq)
	local ids = {}
	for k in sq:squad_members() do ids[#ids + 1] = k.id end
	table.sort(ids)
	return ids
end

-- Held where it stands by the squad's own __lock: without a target its people idle in covers within 15 m.
local function spawn_squad(vid)
	local section = "stalker_sim_squad_novice"
	local pos, gv = level.vertex_position(vid), db.actor:game_vertex_id()
	local sq = alife():create(section, pos, vid, gv)
	if not sq then return end
	sq:create_npc(nil, pos, vid, gv)
	sq.__lock = true
	local ids = member_ids(sq)
	while #ids > 4 do
		sq:remove_npc(table.remove(ids))
	end
	local ini, npc_section = system_ini(), nil
	for _, key in ipairs({"npc", "npc_random"}) do
		local list = not npc_section and ini:line_exist(section, key) and ini:r_string_ex(section, key)
		npc_section = npc_section or list and string.match(list, "[^,%s]+")
	end
	while npc_section and #ids < 4 do
		sq:add_squad_member(npc_section, pos, vid, gv)
		ids = member_ids(sq)
	end
	for _, id in ipairs(ids) do
		local se = alife():object(id)
		if se then SIMBOARD:setup_squad_and_group(se) end
		people[#people + 1] = id
	end
	squads[#squads + 1] = sq
end

local function each_online(f)
	for _, id in ipairs(people) do
		local npc = level.object_by_id(id)
		if npc and npc:alive() then f(npc, id) end
	end
end

local function count_online()
	local n = 0
	each_online(function() n = n + 1 end)
	return n
end

local function count_alarmed()
	local n = 0
	each_online(function(npc) if npc:best_danger() or npc:best_enemy() then n = n + 1 end end)
	return n
end

local function shoot()
	level.ai_noise(vector():set(place.x, place.y + 1.5, place.z), 1, "shot", nil)
end

-- The first specific_update takes the squad off what it did, the second one gives it the way to go: in play the two are
-- a second or more apart and each squad has its own, here all are sent at once.
local function blow_out()
	surge_manager.start_surge()
	for _, sq in ipairs(squads) do
		sq.__lock = nil
		sq.scripted_target = shelter:name()
		sq:specific_update(shelter.id)
		sq:specific_update(shelter.id)
	end
end

local function open_window(name, act)
	local stood = {}
	each_online(function(npc, id) stood[id] = vector():set(npc:position()) end)
	cmd("dar_scheduler") -- its sums begin anew once they are said
	cmd("dar_hitches reset")
	if qa_alarm_ways ~= false then cmd("dar_path_log") end
	say("window=%s begins", name)
	window = {name = name, act = act, stood = stood, times = {}, last = 0, own = 0, clock = profile_timer()}
end

local function close_window()
	local w = window
	window = nil
	table.sort(w.times)
	local n, sum, slow, moved = #w.times, 0, 0, 0
	for _, t in ipairs(w.times) do
		sum = sum + t
		if t > 33 then slow = slow + 1 end
	end
	each_online(function(npc, id)
		if w.stood[id] and npc:position():distance_to(w.stood[id]) > 5 then moved = moved + 1 end
	end)
	say("window=%s frames=%d longest=%.1f p99=%.1f mean=%.1f over_33=%d own=%.1f people=%d moved=%d alarmed=%d surge=%s", w.name,
		n, w.times[n], w.times[math.ceil(n * 0.99)], sum / n, slow, w.own, count_online(), moved, count_alarmed(),
		tostring(surge_manager.is_started() == true))
	cmd("dar_scheduler")
	if qa_alarm_ways ~= false then cmd("dar_path_log") end
	cmd("dar_hitches")
	say("window=%s ends", w.name)
end

-- A frame lasts from one update of the player to the next. The frame that opens a window belongs to none.
local function measure(now)
	local w = window
	if w.ends then
		w.clock:stop()
		local at = w.clock:time() / 1000
		w.times[#w.times + 1], w.last = at - w.last, at
		if now >= w.ends then return close_window() end
	else
		w.ends = now + WINDOW_MS
		if qa_alarm_trace == w.name then cmd("dar_trace 120") end
		local own = profile_timer()
		own:start()
		if w.act then w.act() end
		own:stop()
		w.own = own:time() / 1000
	end
	w.clock:start()
end

local function step()
	local now = time_global()
	if window then return measure(now) end
	local past = now - since

	if stage == "wait" then
		cmd("g_god on")
		cmd("ai_ignore_actor 1")
		local vid = db.actor:level_vertex_id()
		place = vector():set(level.vertex_position(vid))
		spots = find_spots(vid)
		local d
		shelter, d = find_shelter()
		if #spots == 0 or not shelter then
			return finish(#spots == 0 and "no_room_around_the_player" or "no_shelter_on_the_level")
		end
		say("level=%s spots=%d shelter=%s distance=%.0f", level.name(), #spots, shelter:name(), d)
		go("spawn", now)
	elseif stage == "spawn" then
		if #people >= (qa_alarm_people or 60) then
			go("settle", now)
		elseif frames % 10 == 0 then
			local before = #people
			spawn_squad(spots[#squads % #spots + 1])
			if #people == before then return finish("no_squad_was_made") end
		end
	elseif stage == "settle" and past > SETTLE_MS then
		local online = count_online()
		if online < #people and past < SETTLE_MOST_MS then return end
		say("asked=%d online=%d", #people, online)
		if online == 0 then return finish("nobody_is_online") end
		open_window("calm")
		go("calm", now)
	elseif stage == "calm" then
		open_window("shot", shoot)
		go("shot", now)
	elseif stage == "shot" and (past > WINDOW_MS + CALM_AGAIN_MS or count_alarmed() == 0) then
		-- Who minds a danger does not go where the squad is sent.
		open_window("blowout", blow_out)
		go("blowout", now)
	elseif stage == "blowout" then
		finish("ok")
	end
end

local function on_update()
	if not db.actor or stage == "end" then return end
	device():pause(false)
	frames = frames + 1
	if frames < 120 then return end
	local ok, err = pcall(step)
	if not ok then
		say("error %s", tostring(err))
		finish("error")
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

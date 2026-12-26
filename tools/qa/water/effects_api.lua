-- What scripts may do with effects and crowds (docs\dead-air\EFFECTS.md, "Scripts"), one after another, each checked:
-- tools\qa\stand\Invoke-Stand.ps1 -Scenario effects_api -Save qa_meadow. A line of the log for whatever does not hold.
local frames, failed, checks = 0, 0, 0
local pack, puff, loaded, bytes, place, lane, last_lane, listener, heard, first
local steps

local function check(name, holds, got)
	checks = checks + 1
	if not holds then
		failed = failed + 1
		printf("[qa] effects_api: '" .. name .. "' does not hold, got " .. tostring(got))
	end
end

local function ahead(far)
	local p, d = db.actor:position(), device().cam_dir
	return vector():set(p.x + d.x * far, p.y, p.z + d.z * far)
end

local function start()
	check("a known effect exists", effects.exists("qa\\api"))
	check("an unknown one does not", not effects.exists("qa\\nobody"))
	place = crowds.add_place("qa_bed", ahead(6), vector():set(0, 0, 1))
	lane = crowds.add_lane("qa_lane", { ahead(4), ahead(8) })
	last_lane = crowds.add_lane("qa_lane", { ahead(8), ahead(12) })
	crowds.lead_lane(lane, last_lane)
	crowds.open_lane(last_lane, false)
	check("places and lanes have numbers", place ~= 0 and lane ~= 0 and last_lane ~= lane, place)
	check("a lane of one point is refused", crowds.add_lane("qa_lane", { ahead(4) }) == 0)
	pack = effects.play("qa\\api", ahead(5))
	puff = effects.play_on(db.actor, "qa\\api")
	check("it plays", pack:playing() and puff:playing())
	check("an unknown one plays nothing", not effects.play("qa\\nobody", ahead(5)):playing())
	check("a number is set", pack:set("strength", 3))
	check("a vector is set", pack:set("way", vector():set(1, 2, 3)))
	check("a list is set", pack:set("tint", { 1, 0.5, 0.25, 1 }))
	check("an unknown name is not", not pack:set("nobody", 3))
	listener = effects.listen("qa_told", function(record, by) heard = { record = record, by = by } end)
end

local function agents()
	check("they are born", pack:count() == 20, pack:count())
	local near = pack:near("agents", ahead(5), 50)
	check("all of them are found", #near == 20, #near)
	first = near[1]
	check("a number is read", pack:get_of("agents", first, "strength") == 3, pack:get_of("agents", first, "strength"))
	local at = pack:get_of("agents", first, "position")
	check("a place is read", at and at:distance_to(ahead(5)) < 20, at)
	check("a truth is read", pack:get_of("agents", first, "is_there") == false)
	check("nobody is not read", pack:get_of("agents", 123456, "strength") == nil)
	check("a number is written", pack:set_of("agents", first, "strength", 7))
	check("and stays", pack:get_of("agents", first, "strength") == 7)
	check("one is called", pack:call_one("agents", first, "startled", ahead(5), 2))
	check("those about are called", pack:call("agents", "startled", ahead(5), 50, 1) == 20)
	check("one tells all", effects.tell("qa_ask", { position = ahead(7), loudness = 2 }))
	check("one is told alone", pack:tell("qa_ask", { position = ahead(7), loudness = 5 }))
	check("an unknown channel is not told", not effects.tell("qa_nobody", {}))
end

local function answers()
	check("they were startled, once in a tick", pack:get_of("agents", first, "startles") == 1, pack:get_of("agents", first, "startles"))
	check("the script heard them", heard ~= nil)
	if heard then
		check("with a number", heard.record.loudness == 5 or heard.record.loudness == 2, heard.record.loudness)
		check("and with a place", heard.record.position:distance_to(ahead(7)) < 1, heard.record.position)
		check("and from whom", heard.by:playing())
	end
	effects.forget(listener)
	check("somebody has the place", crowds.is_taken(place))
	check("one is removed", pack:remove_one("agents", first))
	bytes = pack:save()
	check("it is kept", #bytes > 100, #bytes)
	pack:remove()
	loaded = effects.load(bytes)
	check("it is there again", loaded:playing())
	check("broken bytes are none", not effects.load("nothing"):playing())
end

local function restored()
	check("the old one is gone", not pack:playing())
	check("with those it had", loaded:near("agents", ahead(5), 50) and #loaded:near("agents", ahead(5), 50) == 19, #loaded:near("agents", ahead(5), 50))
	local far = puff:position():distance_to(db.actor:position())
	check("it is on the actor", far < 1, far)
	puff:pause(true) puff:pause(false) puff:hide(true) puff:hide(false) puff:speed(2) puff:restart()
	loaded:move(ahead(9))
	check("it moves", loaded:position():distance_to(ahead(9)) < 0.1)
	loaded:move(ahead(9), vector():set(1, 0, 0))
	loaded:stop() puff:remove()
	crowds.remove_place(place)
	check("the place is gone", not crowds.is_taken(place))
end

local function on_update()
	if not db.actor then return end
	frames = frames + 1
	steps = steps or { [120] = start, [180] = agents, [420] = answers, [430] = restored }
	if steps[frames] then steps[frames]() end
	if frames == 440 then
		printf(string.format("[qa] effects_api: %d checks, %d failed", checks, failed))
		printf("DA_WATER_PROBE_DONE")
		get_console():execute("flush")
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

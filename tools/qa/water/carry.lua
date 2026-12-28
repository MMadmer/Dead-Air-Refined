-- What the player carries: a box and a body are taken with bare hands before him, and he goes back with each.
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name carry -Scenario carry -Save qa_meadow -Seconds 90
--
-- "[qa] carry <what>: taken" when the thing followed him.
local frames, stage, t0 = 0, 1, 0
local thing, from, look, back
local function cmd(s) get_console():execute(s) end
local function say(...) printf("%s", string.format(...)) end
local function tap(name)
	level.press_action(level.action_id(name))
	level.release_action(level.action_id(name))
end

local function before(far)
	local at = vector():set(db.actor:direction()):mul(far)
	at.y = 0
	return vector():set(db.actor:position()):add(at)
end

local steps = {}
local function step(wait, fn) steps[#steps + 1] = { wait, fn } end

-- by: how it is taken; armed: with a weapon in the hands.
local function carry(name, make, by, armed)
	step(500, function() thing = make() end)
	step(2500, function()
		local object = level.object_by_id(thing.id)
		if not object then return say("[qa] carry %s FAIL: nothing was made", name) end
		if object.kill and IsStalker(object) then object:kill(object) end
	end)
	step(3500, function()
		local object = level.object_by_id(thing.id)
		-- He stands a step from it.
		local at = vector():set(object:position())
		local way = vector():set(db.actor:position()):sub(at)
		way.y = 0
		if way:magnitude() < 0.1 then way:set(1, 0, 0) end
		way:normalize():mul(0.9)
		db.actor:set_actor_position(at:add(way))
		look = object
		db.actor:activate_slot(armed and 1 or 0)
	end)
	step(2500, function()
		local seen = level.get_target_obj()
		say("[qa] carry %s: %s at %.2f m, looks at %s (%.2f m, element %s)", name, look:get_visual_name(),
			look:position():distance_to(db.actor:position()), seen and seen:name() or "nothing", level.get_target_dist(),
			tostring(level.get_target_element()))
		by(true)
	end)
	step(1500, function()
		by(false)
		from = vector():set(look:position())
		back = true
	end)
	step(2500, function()
		back = false
		level.release_action(level.action_id("back"))
		local gone = look:position():distance_to(from)
		say("[qa] carry %s: %s, moved %.2f m, he is %.2f m away", name, gone > 1 and "taken" or "FAIL", gone,
			look:position():distance_to(db.actor:position()))
		by(true)
	end)
	step(200, function()
		by(false)
	end)
	step(1000, function() alife():release(alife():object(thing.id), true) end)
end

local function hands(down)
	if down then tap("wpn_fire") end
end
local function pad(down) cmd("dar_pad y " .. (down and 1 or 0)) end
local function of(section, far)
	return function() return alife():create(section, before(far), db.actor:level_vertex_id(), db.actor:game_vertex_id()) end
end

carry("box", of("balon_01", 1.1), hands)
carry("body", of("sim_default_bandit_1", 0.8), hands)
carry("body by the pad, armed", of("sim_default_bandit_1", 0.8), pad, true)

local function on_update()
	if not db.actor then return end
	frames = frames + 1
	if frames < 90 then return end
	device():pause(false)
	if frames == 90 then
		cmd("g_god on")
		cmd("dar_pad connect xbox")
		alife():create("wpn_knife", db.actor:position(), db.actor:level_vertex_id(), db.actor:game_vertex_id(), db.actor:id())
		t0 = time_global()
	end
	if look then
		local ok = pcall(function()
			local dir = vector():set(IsStalker(look) and look:bone_position("bip01_spine") or vector():set(look:position()):add(vector():set(0, 0.15, 0)))
				:sub(device().cam_pos)
			db.actor:set_actor_direction(-dir:getH(), -dir:getP())
		end)
		if not ok then look = nil end
	end
	if back then level.hold_action(level.action_id("back")) end
	if stage <= #steps then
		if time_global() - t0 > steps[stage][1] then
			local run = steps[stage][2]
			stage, t0 = stage + 1, time_global()
			run()
		end
	elseif stage == #steps + 1 then
		stage = stage + 1
		printf("DA_WATER_PROBE_DONE")
		cmd("flush")
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

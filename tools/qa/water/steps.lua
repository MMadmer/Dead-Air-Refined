-- A run told step by step: qa_steps(q) of the globals is a function that goes on over many frames, one step after another
-- (tools\qa\stand\Invoke-Stand.ps1 -Scenario steps -Save foliage -Tga -Globals (Get-Content -Raw steps_of_mine.lua)).
--
--   q.cmd("r__gpu_log 30", ...)       console commands
--   q.wait(ms)                        lets the game run, by the wall clock
--   q.till(ms, test)                  the same until test() holds; whether it did
--   q.sky("af3_bright_clear_4", 22.5) the weather and the hour, both at once and pinned
--   q.look(from, to)                  the camera stands at one point and looks at another
--   q.view(place, far, up, side)      the same, from a side the place can be seen from
--   q.shot("name")                    the finished frame; the shots of a run are in the order of its "[qa] shot" lines,
--                                     a second apart at least
--   q.measure("name", ms)             brackets a stretch with "[qa] begin <name>" and "[qa] end <name> fps=.. longest=.."
--   q.say("text %d", ...)             a line of the log
--   q.v(x, y, z), q.ground(place)     a vector; the ground under a place
--   q.eye, q.way                      where the camera of the save stood and looked
local q = {}
local step, frames, last = nil, 0, 0
local longest, counted, shot_at

-- Milliseconds by the clock of the wall: time_factor does not slow it.
local function clock() return os.clock() * 1000 end
local function cmd(line) get_console():execute(line) end

function q.cmd(...) for _, line in ipairs({ ... }) do cmd(line) end end
function q.say(text, ...) printf("%s", "[qa] " .. string.format(text, ...)) cmd("flush") end
function q.v(x, y, z) return vector():set(x, y, z) end

function q.till(ms, test)
	local ends = clock() + ms
	repeat
		coroutine.yield()
		if test() then return true end
	until clock() >= ends
	return false
end
function q.wait(ms) q.till(ms, function() return false end) end

function q.sky(weather, hour)
	if weather then level.set_weather(weather, true) end
	if hour then
		local minutes = math.floor(hour * 60 + 0.5) - level.get_time_hours() * 60 - level.get_time_minutes()
		minutes = minutes % (24 * 60)
		cmd(string.format("env_time_pin %02d:%02d", math.floor(hour), math.floor(hour * 60 + 0.5) % 60))
		level.change_game_time(0, math.floor(minutes / 60), minutes % 60)
	end
end

function q.look(from, to)
	local way = vector():set(to):sub(from):normalize()
	level.set_cam_custom_position_direction(vector():set(from), q.v(way:getH(), way:getP(), 0), 0, true, true)
end

-- Can one point be seen from another?
function q.sees(from, to)
	local way, ray = vector():set(to):sub(from), ray_pick()
	local far = way:magnitude()
	ray:set_position(from)
	ray:set_direction(way:normalize())
	ray:set_flags(2)
	ray:set_range(far - 0.3)
	return not ray:query()
end

-- The camera looks at a place from a distance and a height over the ground, from the side it can be seen from, the one
-- towards `side` before the others; whether there is such a side.
function q.view(place, far, up, side)
	local first = side and math.atan2(side.z - place.z, side.x - place.x) or 0
	for turn = 0, 15 do
		local at = first + math.floor((turn + 1) / 2) * (turn % 2 == 0 and 1 or -1) * math.pi / 8
		local from = q.ground(q.v(place.x + math.cos(at) * far, place.y, place.z + math.sin(at) * far))
		from.y = from.y + up
		if q.sees(from, place) then q.look(from, place) return true end
	end
	q.say("no side to see %.0f %.0f %.0f from", place.x, place.y, place.z)
	return false
end

function q.ground(place)
	local ray = ray_pick()
	ray:set_position(q.v(place.x, place.y + 30, place.z))
	ray:set_direction(q.v(0, -1, 0))
	ray:set_flags(2)
	ray:set_range(200)
	return ray:query() and q.v(place.x, place.y + 30 - ray:get_distance(), place.z) or place
end

-- The pictures are named by the second: two of one second would be one file.
function q.shot(name)
	q.till(1100, function() return not shot_at or clock() - shot_at >= 1100 end)
	shot_at = clock()
	cmd("r__screenshot_every 1")
	coroutine.yield()
	cmd("r__screenshot_every 0")
	q.say("shot %s", name)
	coroutine.yield()
end

function q.measure(name, ms)
	q.say("begin %s", name)
	longest, counted = 0, 0
	local began = clock()
	q.wait(ms)
	q.say("end %s fps=%.1f longest=%d", name, counted * 1000 / (clock() - began), longest)
end

local function on_update()
	if not db.actor then return end
	frames = frames + 1
	if frames == 1 then cmd("hud_weapon 0") cmd("g_god on") cmd("r2_tonemap_adaptation 10") end
	if frames < 120 then return end
	local now = clock()
	if counted then longest, counted = math.max(longest, now - last), counted + 1 end
	last = now
	if not step then
		q.eye, q.way = vector():set(device().cam_pos), vector():set(device().cam_dir)
		step = coroutine.create(function() qa_steps(q) q.wait(1000) end) -- (the last picture is written beside the game)
	end
	if coroutine.status(step) == "dead" then return end
	local fine, what = coroutine.resume(step)
	if not fine then q.say("the steps broke: %s", what) end
	if coroutine.status(step) == "dead" then
		printf("%s", "DA_WATER_PROBE_DONE")
		cmd("flush")
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

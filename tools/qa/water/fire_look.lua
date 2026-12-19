-- The campfires of a save, looked at the way a player meets them (docs/dead-air/FIRE.md): the save's own view first,
-- then the nearest fire from the steps of qa_fire_plan, every step recorded by r__capture. Nothing of the save's
-- weather or wind is changed. A step is "<metres from the fire>,<seconds>,<fps>" and then words split by "|":
--   off      the fire is put out as the recording starts (what follows is the flame going out and its smoke)
--   on       the fire is lit as the recording starts
--   night    the game's clock is moved to one in the morning before the step (once: later steps stay there)
--   rate=<steps a second>   r__fire_fluid_rate for this step and the ones after it
--   side=<radians>   round the fire from the player's side of it
--   up=<metres>      the eye over the fire's origin (1.3)
-- "[qa] fire step <n> <step>" marks each one; "[qa] fire at ..." lists the campfires within 90 m.
--   qa_fire_plan = "3,3,10;8,2,10;3,12,5|off"
--
--   tools\qa\Run-WaterQa.ps1 -Name fire-look -Scenario fire_look -Save fire -KeepShaderCache -Seconds 120 -ExtraArgs "-r6"
local c = get_console()
local stage, t0, frames = "start", 0, 0
local fire, home
local plan, step = {}, 0

local function cmd(s) c:execute(s) end
local function say(s) printf(s) cmd("flush") end

local function campfires()
	local list = {}
	local me = db.actor:position()
	for _, t in pairs(db.campfire_table_by_smart_names or {}) do
		for _, binder in pairs(t) do
			local obj = binder and binder.object
			if obj and binder.campfire then
				list[#list + 1] = { binder = binder, pos = obj:position(), dist = obj:position():distance_to(me) }
			end
		end
	end
	table.sort(list, function(a, b) return a.dist < b.dist end)
	return list
end

local function stand(s)
	local fp = fire.pos
	local d = vector():set(home.x - fp.x, 0, home.z - fp.z)
	if d:magnitude() < 0.01 then d:set(1, 0, 0) end
	d:normalize()
	local a = s.side or 0
	local dx, dz = d.x * math.cos(a) - d.z * math.sin(a), d.x * math.sin(a) + d.z * math.cos(a)
	local up = s.up or 1.3
	local pos = vector():set(fp.x + dx * s.dist, fp.y + up, fp.z + dz * s.dist)
	local to = vector():set(fp.x - pos.x, fp.y + (s.at or 0.7) - pos.y, fp.z - pos.z):normalize()
	level.set_cam_custom_position_direction(pos, vector():set(to:getH(), to:getP(), 0), 0, false, false)
end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 120 then return end
	local now = time_global()
	local function go(s) stage, t0 = s, now end

	if stage == "start" then
		cmd("g_god on")
		cmd("r__gpu_log 30")
		home = vector():set(db.actor:position())
		local list = campfires()
		for i, f in ipairs(list) do
			if f.dist < 90 then
				say(string.format("[qa] fire at %.1f,%.1f,%.1f dist %.1f %s", f.pos.x, f.pos.y, f.pos.z, f.dist,
					f.binder.campfire:is_on() and "on" or "off"))
			end
		end
		fire = list[1]
		for item in string.gmatch(qa_fire_plan or "3,3,10;8,2,10;3,12,5|off", "[^;]+") do
			local s = { label = item }
			for part in string.gmatch(item, "[^|]+") do
				if not s.dist then
					local n = {}
					for x in string.gmatch(part, "[^,]+") do n[#n + 1] = tonumber(x) end
					s.dist, s.seconds, s.fps = n[1] or 3, n[2] or 2, n[3] or 10
				elseif part == "off" or part == "on" then s.turn = part
				elseif part == "night" then s.night = true
				else
					local k, v = string.match(part, "^(%a+)=(.+)$")
					if k then s[k] = tonumber(v) end
				end
			end
			plan[#plan + 1] = s
		end
		say("[qa] fire level " .. level.name() .. " renderer " .. c:get_string("renderer") .. " hour " ..
			level.get_time_hours() .. " weather " .. tostring(level.get_weather()))
		-- The save's own view, as the player left it.
		say("[qa] fire step 00 view")
		cmd("r__capture 3 10")
		go("view")
	elseif stage == "view" and now - t0 > 3600 then
		cmd("hud_weapon 0")
		cmd("hud_draw 0")
		go("next")
	elseif stage == "next" then
		step = step + 1
		local s = plan[step]
		if not s or not fire then
			go("done")
			return
		end
		if s.night then
			level.change_game_time(0, (25 - level.get_time_hours()) % 24, 0)
			local wm = level_weathers and level_weathers.get_weather_manager and level_weathers.get_weather_manager()
			if wm and wm.forced_weather_change then wm:forced_weather_change() end
		end
		if s.rate then cmd("r__fire_fluid_rate " .. s.rate) end
		stand(s)
		go("settle")
	elseif stage == "settle" and now - t0 > (plan[step].night and 5000 or 1500) then
		local s = plan[step]
		if s.turn == "off" and fire.binder.campfire:is_on() then fire.binder.campfire:turn_off() end
		if s.turn == "on" and not fire.binder.campfire:is_on() then fire.binder.campfire:turn_on() end
		say(string.format("[qa] fire step %02d %s", step, s.label))
		cmd(string.format("r__capture %d %d", s.seconds, s.fps))
		go("record")
	elseif stage == "record" and now - t0 > plan[step].seconds * 1000 + 600 then
		go("next")
	elseif stage == "done" then
		cmd("r__gpu_log 0")
		cmd("hud_draw 1")
		level.remove_cam_custom_position_direction()
		say("[qa] fire DONE")
		say("DA_WATER_PROBE_DONE")
		stage = "end"
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

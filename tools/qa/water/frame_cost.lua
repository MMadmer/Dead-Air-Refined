-- What a frame of a save costs, whole: the card by pass, the frame rate, every thread's load and the game thread's
-- functions, the video memory. Nothing is pinned or changed: the player's settings, weather and people.
--
-- The save's own view first with the pass timers on (r__gpu_log), then the three other sides from the same place, then the
-- save's view again with the timers off, which shows what the timers themselves cost; then the sampling profiler over
-- all threads and over the game thread alone, and the census of the video memory. "[qa] cost <part> ..." marks each.
--   qa_cost_callers = { "name", ... }   symbols whose callers are printed after the game thread's profile
--   qa_cost_weather = "<cycle>"         the weather held for the run: two programs are compared under one sky
--   qa_cost_climate = "clear_steady 0 20"   what qa_climate_force is given with it
--   qa_cost_hour = 23                   the hour the run begins at
--
--   tools\qa\Run-WaterQa.ps1 -Name cost -Scenario frame_cost -Save <save> -KeepShaderCache -Seconds 260 -ExtraArgs "-always_active"
local stage, since, frames, frames0 = "wait", 0, 0, 0
local turn, home, look = 0, nil, nil

local function cmd(s) get_console():execute(s) end
local function say(...) printf(string.format(...)) cmd("flush") end

local function go(name, now) stage, since, frames0 = name, now, frames end

local function rate(part, now)
	local n = frames - frames0
	say("[qa] cost %s: %.2f ms, %.1f fps over %d frames", part, (now - since) / n, n * 1000 / (now - since), n)
end

local function side(n)
	local h = look:getH() + n * math.pi / 2
	level.set_cam_custom_position_direction(home, vector():set(h, 0, 0), 0, false, false)
end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 120 then return end
	local now = time_global()
	local past = now - since

	if stage == "wait" then
		local c = get_console()
		cmd("g_god on")
		if qa_cost_weather then
			level.set_weather(qa_cost_weather, true)
			cmd("qa_climate_force " .. (qa_cost_climate or "clear_steady 0 20"))
		end
		if qa_cost_hour then
			level.change_game_time(0, (qa_cost_hour - level.get_time_hours()) % 24, 0)
		end
		say("[qa] cost level %s hour %d:%02d weather %s renderer %s mode %s dlss %s rt %s", level.name(), level.get_time_hours(),
			level.get_time_minutes(), tostring(level.get_weather()), tostring(c:get_string("renderer")), tostring(c:get_string("vid_mode")),
			tostring(c:get_string("r__dlss")), tostring(c:get_string("r__rt_quality")))
		go("settle", now)
	-- The billboards bake and the level's shaders and textures arrive over the first seconds.
	elseif stage == "settle" and past > 25000 then
		home, look = vector():set(device().cam_pos), vector():set(device().cam_dir)
		say("[qa] cost part view")
		cmd("r__gpu_log 30")
		go("view", now)
	elseif stage == "view" and past > 12000 then
		rate("view", now)
		cmd("r__gpu_log 0")
		go("turn", now)
	elseif stage == "turn" then
		turn = turn + 1
		if turn > 3 then
			level.remove_cam_custom_position_direction()
			go("back", now)
			return
		end
		side(turn)
		go("turned", now)
	elseif stage == "turned" and past > 4000 then
		say("[qa] cost part side%d", turn)
		cmd("r__gpu_log 30")
		go("side", now)
	elseif stage == "side" and past > 6000 then
		rate("side" .. turn, now)
		cmd("r__gpu_log 0")
		go("turn", now)
	elseif stage == "back" and past > 4000 then
		go("plain", now)
	elseif stage == "plain" and past > 10000 then
		rate("plain", now)
		say("[qa] cost part threads")
		cmd("dar_profile_start 250 all")
		go("threads", now)
	elseif stage == "threads" and past > 14000 then
		rate("threads", now)
		cmd("dar_profile_stop 60")
		go("rest", now)
	elseif stage == "rest" and past > 2000 then
		say("[qa] cost part game")
		cmd("dar_profile_start 1000")
		go("game", now)
	elseif stage == "game" and past > 12000 then
		rate("game", now)
		cmd("dar_profile_stop 70")
		for _, name in ipairs(qa_cost_callers or {}) do cmd("dar_profile_callers " .. name) end
		go("memory", now)
	elseif stage == "memory" and past > 1000 then
		say("[qa] cost part memory")
		cmd("r__vram_census")
		cmd("r__capture 1 1")
		go("last", now)
	elseif stage == "last" and past > 2500 then
		say("DA_WATER_PROBE_DONE")
		stage = "end"
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

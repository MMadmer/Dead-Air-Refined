-- The player's own shadow on what stands before him: he is put at a place, turned, and every frame is kept while he
-- stands and while he steps aside by the same amount every frame. A frame whose shadow is not its neighbours' is one
-- that flickered (tools\qa\frame_flips.py).
--
--   qa_ps_at = "x,z,near y"     where he stands, on the AI's ground beside it and let fall; qa_ps_look = "heading,pitch" degrees
--   qa_ps_step = 0.02           metres aside a frame in the second half
--   qa_ps_frames = 60           frames of each half
--   qa_ps_tour = 8              in place of the halves: that many places on a ring round the first one, a whole turn in
--                               each with another slot in the hands, for the log's own word
--   qa_ps_parts = "label|command|command; label|..."   the halves again under other settings
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name shadow -Scenario player_shadow -Save foliage -Globals 'qa_ps_at = "..."'
local stage, t0, frames, n, part = "boot", 0, 0, 0, 0
local at, look, plan
local function cmd(s) get_console():execute(s) end
local function say(s) printf(s) cmd("flush") end
local function numbers(text)
	local t = {}
	for x in string.gmatch(text or "", "[^,]+") do t[#t + 1] = tonumber(x) end
	return t
end
local function place(aside)
	local h = math.rad(look[1])
	local x, z = at[1] - math.sin(h + math.rad(90)) * aside, at[2] + math.cos(h + math.rad(90)) * aside
	db.actor:set_actor_position(vector():set(x, aside > 0 and db.actor:position().y or at.y, z))
	db.actor:set_actor_direction(-h, math.rad(look[2]))
end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 60 then return end
	local now = time_global()
	local function go(s) stage, t0, n = s, now, 0 end
	if stage == "boot" then
		level.set_time_factor(0.0001)
		if qa_water_weather ~= "" then level.set_weather(qa_water_weather, true) end
		if qa_ps_hour then
			local delta = math.floor(qa_ps_hour * 60 - level.get_time_hours() * 60 - level.get_time_minutes() + 24 * 60) % (24 * 60)
			level.change_game_time(0, math.floor(delta / 60), delta % 60)
		end
		cmd("g_god on")
		cmd("hud_draw off")
		at, look = numbers(qa_ps_at), numbers(qa_ps_look)
		at.y = level.vertex_position(level.vertex_id(vector():set(at[1], at[3], at[2]))).y
		if math.abs(at.y - at[3]) > 1.5 then at.y = at[3] end
		at.y = at.y + 0.3
		plan = {}
		for p in string.gmatch(qa_ps_parts or "base", "[^;]+") do plan[#plan + 1] = p end
		place(0)
		go("settle")
	elseif stage == "settle" and now - t0 > 5000 then
		go(qa_ps_tour and "tour" or "part")
	elseif stage == "tour" then
		n = n + 1
		local stop, step = math.floor(n / 180), n % 180
		if stop >= qa_ps_tour then
			say("DA_WATER_PROBE_DONE")
			go("done")
			return
		end
		if step == 0 then
			local a = stop * 2 * math.pi / qa_ps_tour
			local p = vector():set(at[1] + 25 * math.cos(a), at.y, at[2] + 25 * math.sin(a))
			p.y = level.vertex_position(level.vertex_id(p)).y + 0.3
			db.actor:set_actor_position(p)
			db.actor:activate_slot(stop % 4)
			say(string.format("[qa] tour %d slot %d at %.1f %.1f %.1f", stop, stop % 4, p.x, p.y, p.z))
		end
		db.actor:set_actor_direction(-math.rad(2 * step), 0)
	elseif stage == "part" then
		part = part + 1
		if not plan[part] then
			say("DA_WATER_PROBE_DONE")
			go("done")
			return
		end
		local first = true
		for s in string.gmatch(plan[part], "[^|]+") do
			if first then say(string.format("[qa] part %s at %.2f %.2f %.2f", s, db.actor:position().x, db.actor:position().y, db.actor:position().z)) else cmd(s) end
			first = false
		end
		place(0)
		go("wait")
	elseif stage == "wait" and now - t0 > 2000 then
		cmd(string.format("r__capture %.3f 60 cine", 2 * (qa_ps_frames or 60) / 60))
		go("walk")
	elseif stage == "walk" then
		n = n + 1
		local aside = n - (qa_ps_frames or 60)
		if aside > 0 then place(aside * (qa_ps_step or 0.02)) end
		if aside > (qa_ps_frames or 60) + 20 then go("part") end
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

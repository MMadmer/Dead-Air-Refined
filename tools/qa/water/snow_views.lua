-- The snow of a level looked at from a list of places (docs/dead-air/SNOW.md), one shot or one walk each.
--
--   qa_sv_season = "december"   r__season; qa_sv_pin = "january" pins the day instead (qa_season_pin)
--   qa_sv_pack = 0.5            the snowpack's depth, m (none: the climate's own)
--   qa_sv_hour = 13             the clock (none: the save's)
--   qa_sv_cmds = "a|b"          console commands before the first view
--   qa_sv_views = "name:kind:x,y,z:h,p[:commands split by |]; ..."
--       kind  shot   one frame from the eye x,y,z at heading and pitch (degrees); "eye" for the player's own eye,
--                    "walk,x,z,near y,height" for a height over the ground the AI walks
--             aim    one frame from x,y,z looking at the point given instead of h,p (three numbers)
--             walk   every frame of a walk of qa_sv_frames steps of qa_sv_step metres, ahead or to the side (qa_sv_side)
--   qa_sv_list = 200            prints the doors within that many metres ("[qa] door ...") and the player's place
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name snow -Scenario snow_views -Save foliage -Globals '<the above>'
local views, vi, stage, t0, frames, n = {}, 0, "boot", 0, 0, 0
local eye, dir, plan

local function cmd(s) get_console():execute(s) end
local function say(s) printf(s) cmd("flush") end
local function numbers(text)
	local t = {}
	for x in string.gmatch(text or "", "[^,]+") do t[#t + 1] = tonumber(x) end
	return t
end
local function split(text, by)
	local t = {}
	for x in string.gmatch(text or "", "[^" .. by .. "]+") do t[#t + 1] = (x:gsub("^%s+", ""):gsub("%s+$", "")) end
	return t
end
local function cam(p, h, pitch) level.set_cam_custom_position_direction(p, vector():set(h, pitch, 0), 0, false, false) end

local function doors(radius)
	local a = db.actor:position()
	say(string.format("[qa] actor %.2f %.2f %.2f eye %.2f heading %.1f", a.x, a.y, a.z, device().cam_pos.y, math.deg(device().cam_dir:getH())))
	local kinds = {}
	for id = 1, 65534 do
		local o = level.object_by_id(id)
		if o and o:position():distance_to(a) < radius then
			local section = tostring(o:section())
			kinds[section] = (kinds[section] or 0) + 1
			local p = o:position()
			if section:find("door") or tostring(o:get_visual_name()):find("door") then
				say(string.format("[qa] door %s %s %.2f %.2f %.2f dir %.1f", section, tostring(o:get_visual_name()), p.x, p.y, p.z, math.deg(o:direction():getH())))
			end
		end
	end
	for section, count in pairs(kinds) do say(string.format("[qa] kind %s %d", section, count)) end
end

local function start(v)
	for _, s in ipairs(split(v[5], "|")) do cmd(s) end
	local e = numbers(v[3])
	if v[3] == "eye" then
		eye = vector():set(device().cam_pos)
	elseif v[3]:find("^walk,") then
		-- over the ground the AI walks at x, z
		local at = vector():set(e[1], e[3], e[2])
		eye = vector():set(e[1], level.vertex_position(level.vertex_id(at)).y + e[4], e[2])
	else
		eye = vector():set(e[1], e[2], e[3])
	end
	local d = numbers(v[4])
	if v[2] == "aim" then
		dir = vector():set(d[1], d[2], d[3]):sub(eye):normalize()
		dir = { dir:getH(), dir:getP() }
	else
		dir = { math.rad(d[1]), math.rad(d[2]) }
	end
	n = 0
	cam(eye, dir[1], dir[2])
end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 60 then return end
	local now = time_global()
	local function go(s) stage, t0 = s, now end
	if stage == "boot" then
		level.set_time_factor(0.0001)
		if qa_sv_hour then
			local delta = math.floor(qa_sv_hour * 60 - level.get_time_hours() * 60 - level.get_time_minutes() + 24 * 60) % (24 * 60)
			level.change_game_time(0, math.floor(delta / 60), delta % 60)
		end
		if qa_water_weather ~= "" then level.set_weather(qa_water_weather, true) end
		cmd("g_god on")
		if qa_sv_season then cmd("r__season " .. qa_sv_season) end
		if qa_sv_pin then cmd("qa_season_pin " .. qa_sv_pin) end
		for _, s in ipairs(split(qa_sv_cmds, "|")) do cmd(s) end
		go("pack")
	elseif stage == "pack" and now - t0 > 1500 then
		if qa_sv_pack then cmd(string.format("qa_snowpack %.2f 0", qa_sv_pack)) end
		if qa_sv_list then doors(qa_sv_list) end
		cmd("hud_weapon 0")
		cmd("hud_draw off")
		plan = split(qa_sv_views, ";")
		go("settle")
	elseif stage == "settle" and now - t0 > (qa_sv_settle or 6000) then
		go("next")
	elseif stage == "next" then
		vi = vi + 1
		local v = plan[vi] and split(plan[vi], ":")
		if not v then
			say("DA_WATER_PROBE_DONE")
			go("done")
			return
		end
		views[vi] = v
		start(v)
		go("look")
	elseif stage == "look" then
		cam(eye, dir[1], dir[2])
		if now - t0 > (qa_sv_wait or 1300) then
			local v = views[vi]
			say(string.format("[qa] SHOT %s %.2f %.2f %.2f", v[1], eye.x, eye.y, eye.z))
			if v[2] == "walk" then
				cmd(string.format("r__capture %.3f 60 cine", (qa_sv_frames or 60) / 60))
				go("walk")
			else
				cmd("r__screenshot_every 1")
				go("shot")
			end
		end
	elseif stage == "shot" then
		cmd("r__screenshot_every 0")
		-- (the files are named by the second)
		if now - t0 > 1050 then go("next") end
	elseif stage == "walk" then
		n = n + 1
		local s = n * (qa_sv_step or 0.05)
		local h = dir[1] + (qa_sv_side and math.rad(90) or 0)
		cam(vector():set(eye.x - math.sin(h) * s, eye.y, eye.z + math.cos(h) * s), dir[1], dir[2])
		if n > (qa_sv_frames or 60) + 20 then go("next") end
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

-- A wet surface against the sun: the ground made wet at once under the sky of qa_after, and from the save's eye a look to each of qa_sides
-- (eighths of a turn), every one under each step of qa_plan ("base" or console commands split by "|"). r__spec_ggx 3
-- splits the specular light into its parts: red the lights', green the surroundings'. The ground towards the sun is to
-- shine, not to turn white.
--   qa_after = "partly"     the climate's state
--   qa_at = "x,y,z"         the eye's place, the save's own without it
--   qa_hour = 15.5
--   qa_sides = "2,3,4"
--   qa_plan = "base;r__spec_ggx 3;r__rt_reflections 0"
--
--   tools\qa\Run-WaterQa.ps1 -Name wet-sun -Scenario wet_sun -Save qa_meadow -KeepShaderCache -Seconds 120
local c = get_console()
local stage, t0, frames = "start", 0, 0
local eye, side, step, sides, plan = nil, 1, 1, {}, {}

local function cmd(s) c:execute(s) end
local function say(s) printf(s) cmd("flush") end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 120 then return end
	local now = time_global()
	local function go(s) stage, t0 = s, now end

	if stage == "start" then
		level.set_time_factor(0.0001)
		cmd("g_god on")
		cmd("hud_weapon 0")
		cmd("r__season september")
		local h, m = level.get_time_hours(), level.get_time_minutes()
		local delta = (math.floor((qa_hour or 15.5) * 60) - h * 60 - m + 24 * 60) % (24 * 60)
		level.change_game_time(0, math.floor(delta / 60), delta % 60)
		eye = vector():set(device().cam_pos)
		for v in string.gmatch(qa_sides or "2,3,4", "[^,]+") do sides[#sides + 1] = tonumber(v) end
		for v in string.gmatch(qa_plan or "base;r__spec_ggx 3;r__rt_reflections 0", "[^;]+") do plan[#plan + 1] = v end
		if qa_at then
			local x, y, z = qa_at:match("([^,]+),([^,]+),([^,]+)")
			eye:set(tonumber(x), tonumber(y), tonumber(z))
		end
		cmd("r__puddles_force 1")
		cmd("qa_climate_force " .. (qa_after or "partly") .. " 0 14")
		cmd("qa_climate_state")
		say(string.format("[qa] wet eye %.1f %.1f %.1f", eye.x, eye.y, eye.z))
		go("clear")
	elseif stage == "clear" and now - t0 > 6000 then
		go("next")
	elseif stage == "next" then
		if not sides[side] then
			go("done")
			return
		end
		cmd("r__spec_ggx 1")
		cmd("r__rt_reflections 1")
		if plan[step] ~= "base" then
			for part in string.gmatch(plan[step], "[^|]+") do cmd(part) end
		end
		level.set_cam_custom_position_direction(eye, vector():set(sides[side] * 0.7854, -0.22, 0), 0, false, false)
		go("settle")
	elseif stage == "settle" and now - t0 > 1300 then
		say(string.format("[qa] wet shot side %d %s", sides[side], plan[step]))
		cmd("screenshot wet")
		go("shot")
	elseif stage == "shot" and now - t0 > 200 then
		step = step + 1
		if step > #plan then step, side = 1, side + 1 end
		go("next")
	elseif stage == "done" then
		cmd("r__puddles_force 0")
		say("DA_WATER_PROBE_DONE")
		stage = "end"
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

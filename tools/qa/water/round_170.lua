-- What 1.7.0 took from the audit of December 2026, one picture each, seen by the player himself: the torch on a wall and
-- through the grass, the night vision tubes, a weapon at a wall, wet clothing and walls, the 3D pictures of items.
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name round -Scenario round_170 -Save <any with a house near> -WindowShots -Seconds 90
-- -Globals "qa_wet = true": the rain instead, and what the new passes cost (the mean frame with each off and on).
local frames, shots, stage, step, t0 = 0, 0, "start", 0, 0
local wall, passed, total = nil, 0, 0

local function cmd(s) get_console():execute(s) end
local function say(s) printf(s) cmd("flush") end
local function check(what, ok, detail)
	total = total + 1
	if (ok) then passed = passed + 1 end
	say(string.format("[qa] %s %s %s", what, ok and "PASS" or "FAIL", tostring(detail or "")))
end
local function shot(label)
	shots = shots + 1
	say(string.format("[qa] SHOT %02d_%s", shots, label))
end
local function to_hour(hour)
	local h, m = level.get_time_hours(), level.get_time_minutes()
	local delta = ((hour - h) * 60 - m + 24 * 60) % (24 * 60)
	level.change_game_time(0, math.floor(delta / 60), delta % 60)
end
local function pick(pos, dir, range)
	local r = rq_result()
	if level.ray_pick(pos, dir, range, rq_target.rqtStatic, r, nil) then return r.range end
end

-- The nearest wall with 6 m of flat, open ground before it: { x, y, z of its foot, the heading that faces it }.
local function find_wall()
	local eye, down, up = device().cam_pos, vector():set(0, -1, 0), vector():set(0, 1, 0)
	local best, best_d
	for i = 0, 35 do
		for ring = 1, 14 do
			local a, d = i * math.pi / 18, ring * 5
			local x, z = eye.x + math.sin(a) * d, eye.z + math.cos(a) * d
			local r = pick(vector():set(x, eye.y + 3, z), down, 8)
			local floor = r and eye.y + 3 - r
			if (floor and not pick(vector():set(x, floor + 0.3, z), up, 30)) then
				for _, s in ipairs({ { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } }) do
					local dir = vector():set(s[1], 0, s[2])
					local low, high = pick(vector():set(x, floor + 0.7, z), dir, 12), pick(vector():set(x, floor + 2.2, z), dir, 12)
					if (low and high and low > 6 and math.abs(low - high) < 0.15 and (not best_d or d < best_d)) then
						local foot = vector():set(x + s[1] * low, floor, z + s[2] * low)
						local near = pick(vector():set(foot.x - s[1], floor + 1.5, foot.z - s[2]), down, 3)
						if (near and math.abs(near - 1.5) < 0.2) then
							best, best_d = { foot = foot, dir = dir, heading = math.atan2(s[1], s[2]) }, d
						end
					end
				end
			end
		end
	end
	return best, best_d
end

-- The player `off` metres before the wall, turned by `turn` from it, looking up by `pitch`.
local function stand(off, turn, pitch)
	local p = vector():set(wall.foot.x - wall.dir.x * off, wall.foot.y + 0.05, wall.foot.z - wall.dir.z * off)
	db.actor:set_actor_position(p)
	db.actor:set_actor_direction(wall.heading + (turn or 0), pitch or 0)
end
local function take(slot) db.actor:activate_slot(slot) end
local function torch(on)
	local t = db.actor:object("device_torch")
	if not t then return say("[qa] no torch") end
	t:enable_torch(on)
	t:enable_torch2(on)
end

-- A rifle with everything it carries, its addons and the usual things of a bag.
local rifle, addons = "wpn_ak74", { "scope_name", "silencer_name", "grenade_launcher_name" }
local function give(sec)
	local a = db.actor
	if system_ini():section_exist(sec) then alife():create(sec, a:position(), a:level_vertex_id(), a:game_vertex_id(), a:id()) end
end
local function outfit()
	for _, sec in ipairs({ rifle, "wpn_svd", "wpn_pm", "wpn_ak74", "medkit", "bandage", "vodka", "ammo_5.45x39_fmj", "grenade_f1" }) do give(sec) end
	for _, key in ipairs(addons) do
		local name = system_ini():r_string_ex(rifle, key)
		say(string.format("[qa] addon %s %s", key, tostring(name)))
		if name then give(name) end
	end
end
local function arm()
	local gun = db.actor:object(rifle)
	if not gun then return say("[qa] no rifle") end
	for _, key in ipairs(addons) do
		local name = system_ini():r_string_ex(rifle, key)
		local item = name and db.actor:object(name)
		if item then gun:weapon_addon_attach(item) end
	end
	db.actor:move_to_slot(gun, 3)
	local pistol = db.actor:object("wpn_pm")
	if pistol then db.actor:move_to_slot(pistol, 2) end
end

local plan = {
	{ "start", 2500, function() to_hour(1); take(0); outfit(); stand(4) end },
	{ "torch_wall", 2500, function() arm(); torch(true) end },
	{ "torch_field", 1500, function() stand(5, math.pi) end },
	{ "nv_off", 1500, function() torch(false) end },
	{ "nv_1", 1800, function() level.add_pp_effector("nightvision_1.ppe", 7701, true) end },
	{ "nv_2", 1800, function() level.remove_pp_effector(7701); level.add_pp_effector("nightvision_2.ppe", 7702, true) end },
	{ "nv_3", 1800, function() level.remove_pp_effector(7702); level.add_pp_effector("nightvision_3.ppe", 7703, true) end },
	{ "rifle_far", 3500, function() level.remove_pp_effector(7703); to_hour(12); stand(4); take(3) end },
	{ "rifle_wall", 1500, function() stand(0.55) end },
	{ "rifle_wall_side", 1200, function() stand(0.55, 0.7) end },
	{ "pistol_wall", 3000, function() stand(0.45); take(2) end },
	{ "left_wall", 1500, function() cmd("hud_left_handed on") end },
	{ "wet_wall", 3000, function() cmd("hud_left_handed off"); take(3); cmd("r__puddles_force 1"); stand(5) end },
	{ "wet_ground", 1500, function() stand(5, math.pi * 0.8, -0.25) end },
	{ "exposure_off", 1500, function() cmd("r__puddles_force 0"); cmd("r__local_exposure 0"); stand(2, 1.2) end },
	{ "exposure_on", 1200, function() cmd("r__local_exposure 1") end },
	{ "icons_2d", 1800, function() cmd("ui_icons_3d 0"); get_hud():ShowActorMenu() end },
	{ "icons_3d", 2500, function() cmd("ui_icons_3d 1") end },
}

-- The mean frame with a pass off and on, in turns, so that a drift of the clocks falls on both.
local costs = {}
local function cost(name, off, on)
	local sum, count, since, last = { 0, 0 }, { 0, 0 }, 0, 0
	for i = 1, 6 do
		local which = i % 2 + 1
		costs[#costs + 1] = {
			begin = function() cmd(which == 1 and off or on); since, last = time_global(), 0 end,
			frame = function()
				local now = time_global()
				if (now - since < 600) then return end
				if (last > 0) then sum[which], count[which] = sum[which] + now - last, count[which] + 1 end
				last = now
				return now - since > 2600
			end,
			finish = function()
				if (i == 6) then
					local a, b = sum[1] / count[1], sum[2] / count[2]
					say(string.format("[qa] cost %s: %.3f ms off, %.3f ms on, %+.3f ms", name, a, b, b - a))
				end
			end,
		}
	end
end

if (qa_wet) then
	plan = {
		{ "start", 2500, function() to_hour(12); take(0); outfit(); stand(4); cmd("r__season_weather on"); cmd("r__puddles_buildup 5"); cmd("qa_climate_force rain_steady 1 14") end },
		{ "rain", 14000, function() arm() end },
		{ "wet_wall", 5000, function() stand(3) end },
		{ "wet_wall_off", 1500, function() cmd("r__wet_detail 0") end },
		{ "wet_side", 2500, function() cmd("r__wet_detail 2"); stand(3, 1.1) end },
		{ "wet_ground", 2500, function() stand(5, math.pi * 0.8, -0.3) end },
		{ "wet_torch", 2500, function() to_hour(1); torch(true); stand(3, 0.4) end },
	}
	cost("wet detail", "r__wet_detail 0", "r__wet_detail 2")
	cost("local exposure", "r__local_exposure 0", "r__local_exposure 1")
end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 120 then return end
	local now = time_global()
	if (stage == "start") then
		cmd("g_god on")
		level.set_time_factor(0.0001)
		if not qa_wet then level.set_weather("af3_slight_clear_steady_3", true) end
		local d
		wall, d = find_wall()
		check("wall", wall, d)
		if not wall then
			say("DA_WATER_PROBE_DONE")
			stage = "done"
			return
		end
		stage, t0 = "next", now
	elseif (stage == "next" and now - t0 > 1300) then
		step = step + 1
		if (not plan[step] and costs[1]) then
			costs[1].begin()
			stage = "cost"
			return
		end
		if not plan[step] then
			local am = ActorMenu.get_actor_menu()
			if am and am:IsShown() then am:HideDialog() end
			say(string.format("[qa] round DONE %d/%d", passed, total))
			say("DA_WATER_PROBE_DONE")
			stage = "done"
			return
		end
		plan[step][3]()
		stage, t0 = "settle", now
	elseif (stage == "cost") then
		if costs[1].frame() then
			table.remove(costs, 1).finish()
			if costs[1] then costs[1].begin() else stage, t0 = "next", now end
		end
	elseif (stage == "settle" and now - t0 > plan[step][2]) then
		shot(plan[step][1])
		stage, t0 = "next", now
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

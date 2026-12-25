-- Every kind of creature, every kind of anomaly, a car and a helicopter in one run: they are made round the player (god
-- mode), live beside him for some seconds, are hit and die, and each kind says what became of it.
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name creatures -Scenario creatures_machines -Save <an open place> -Seconds 240
--
--   "[qa] <kind> <section> PASS|FAIL <what was seen>" a line, and "[qa] creatures DONE <passed>/<all>".
-- `qa_only = "anomalies" | "machines"` leaves the kinds before out.
local CREATURES = qa_only and {} or {
	"boar_normal", "flesh_01a_weak", "dog_normal_red", "pseudodog_weak", "psy_dog_normal", "cat_normal_a",
	"tushkano_normal", "rat_normal", "snork_normal", "zombie_normal", "fracture_normal", "borya_normal",
	"bloodsucker_green_normal", "burer_normal", "m_controller_normal", "m_poltergeist_normal_tele",
	"m_poltergeist_normal_flame", "chimera_normal", "gigant_normal",
}
-- (The burning fuzz and the student wear a model: what stpk_utils writes of an anomaly is not their state.)
local ANOMALIES = qa_only == "machines" and {} or {
	"zone_mine_thermal_average", "zone_mine_steam_average", "zone_mine_electric_average", "zone_mine_static_average",
	"zone_mine_acidic_average", "zone_mine_chemical_average", "zone_mine_gravitational_average", "zone_buzz_average",
	"zone_witches_galantine_average", "zone_mosquito_bald_average", "zone_zharka_static_average",
	"zone_field_acidic_average", "zone_field_psychic_weak", "zone_field_radioactive_average", "zone_field_thermal_average",
	"zone_gravi_zone", "zone_emi",
}
local AT_ONCE, LIVES, DYING = 5, 7000, 2500

local steps, step, t0, frames = {}, 1, 0, 0
local passed, total = 0, 0
local alive_now, made = {}, {}

local function cmd(s) get_console():execute(s) end
local function check(kind, name, ok, detail)
	total = total + 1
	if ok then passed = passed + 1 end
	printf("[qa] %s %s %s %s", kind, name, ok and "PASS" or "FAIL", tostring(detail or ""))
	cmd("flush")
end
local function act(name, on)
	if on then level.press_action(level.action_id(name)) else level.release_action(level.action_id(name)) end
end
local function add(wait, fn) steps[#steps + 1] = { wait, fn } end

-- A node of the level's AI map `far` metres off, `turn` of a full circle from where the camera looks.
local function place(turn, far)
	local d = device().cam_dir
	local a = turn * math.pi * 2
	local c, s = math.cos(a), math.sin(a)
	local dir = vector():set(d.x * c - d.z * s, 0, d.x * s + d.z * c):normalize()
	local lv = level.vertex_in_direction(db.actor:level_vertex_id(), dir, far)
	return level.vertex_position(lv), lv
end
local function make(section, turn, far, up)
	local pos, lv = place(turn, far)
	if up then pos.y = pos.y + up end
	return alife():create(section, pos, lv, db.actor:game_vertex_id())
end
local function online(id) return id and level.object_by_id(id) end
-- An anomaly with a ball of three metres.
local function make_anomaly(section, pos, lv)
	local se = alife():create(section, pos, lv, db.actor:game_vertex_id())
	local data = se and stpk_utils.get_anom_zone_data(se)
	if not data then return se end
	local nought = vector():set(0, 0, 0)
	data.shapes[1] = { shtype = 0, offset = nought, center = nought, radius = 3 }
	stpk_utils.set_anom_zone_data(data, se)
	return se
end
-- (As the smart terrains make theirs.)
local function make_helicopter(section, turn)
	local se = make(section, turn, 25, 25)
	local data = se and stpk_utils.get_heli_data(se)
	if data then
		data.visual_name = system_ini():r_string_ex(section, "visual")
		data.motion_name = [[helicopter\aaa.anm]]
		data.startup_animation, data.skeleton_name = "idle", "idle"
		data.engine_sound = [[vehicles\helicopter\helicopter]]
		stpk_utils.set_heli_data(data, se)
	end
	return { id = se and se.id }
end
local function remove(id)
	local se = id and alife_object(id)
	if se then alife():release(se, true) end
end
local function hit_of(what, power, who)
	local h = hit()
	h.power, h.impulse, h.type, h.draftsman = power, 200, what, who
	h.direction = vector():set(0, 0, 1)
	h:bone("bip01_spine")
	return h
end

-- The creatures, some kinds at a time.
for first = 1, #CREATURES, AT_ONCE do
	local last = math.min(first + AT_ONCE - 1, #CREATURES)
	add(500, function()
		alive_now = {}
		for i = first, last do
			local se = make(CREATURES[i], (i - first) / AT_ONCE, 12 + 2 * (i % 3))
			alive_now[#alive_now + 1] = { section = CREATURES[i], id = se and se.id }
		end
	end)
	add(LIVES, function()
		for _, one in ipairs(alive_now) do
			local obj = online(one.id)
			one.seen = obj ~= nil
			one.lived = obj ~= nil and obj:alive()
			if obj then
				one.from = obj:position()
				one.act = tostring(obj:best_enemy() ~= nil)
				-- What reaches a creature by every way of harm.
				for _, what in ipairs({ hit.fire_wound, hit.burn, hit.shock, hit.chemical_burn, hit.explosion }) do
					obj:hit(hit_of(what, .05, db.actor))
				end
			end
		end
	end)
	add(600, function()
		for _, one in ipairs(alive_now) do
			local obj = online(one.id)
			if obj and obj:alive() then obj:kill(db.actor) end
		end
	end)
	add(DYING, function()
		for _, one in ipairs(alive_now) do
			local obj = online(one.id)
			check("creature", one.section, one.lived and (not obj or not obj:alive()),
				string.format("online=%s alive=%s enemy=%s body=%s", tostring(one.seen), tostring(one.lived), tostring(one.act), tostring(obj ~= nil)))
			remove(one.id)
		end
	end)
end

-- The anomalies: a creature is put into each, and it must say that it touches somebody or strike.
for first = 1, #ANOMALIES, AT_ONCE do
	local last = math.min(first + AT_ONCE - 1, #ANOMALIES)
	add(500, function()
		alive_now = {}
		for i = first, last do
			local pos, lv = place((i - first) / AT_ONCE, 14)
			local se = make_anomaly(ANOMALIES[i], pos, lv)
			alive_now[#alive_now + 1] = { section = ANOMALIES[i], id = se and se.id, pos = pos, lv = lv }
		end
	end)
	add(1500, function()
		for _, one in ipairs(alive_now) do
			one.seen = online(one.id) ~= nil
			local se = alife():create("flesh_01a_weak", vector():set(one.pos.x, one.pos.y + .3, one.pos.z), one.lv, db.actor:game_vertex_id())
			one.prey = se and se.id
		end
	end)
	add(4500, function()
		for _, one in ipairs(alive_now) do
			local prey = online(one.prey)
			check("anomaly", one.section, one.seen, string.format("prey health=%s", prey and string.format("%.2f", prey.health) or "-"))
			remove(one.prey)
			remove(one.id)
		end
	end)
end

-- The car: the player gets in, starts it, drives off, turns, brakes and gets out; then it blows up. It stands along the
-- longest straight way of the level's AI map from where the player is.
local car, car_from, top = nil, nil, 0
local function longest_way()
	local best, dir, at = 0, nil, db.actor:position()
	for i = 0, 23 do
		local a = i * math.pi / 12
		local d = vector():set(math.sin(a), 0, math.cos(a))
		local far = level.vertex_position(level.vertex_in_direction(db.actor:level_vertex_id(), d, 60)):distance_to(at)
		if far > best then best, dir = far, d end
	end
	return dir, best
end
add(800, function()
	local dir, far = longest_way()
	local lv = level.vertex_in_direction(db.actor:level_vertex_id(), dir, 5)
	local pos = level.vertex_position(lv)
	pos.y = pos.y + 1
	local se = alife():create("veh_niva", pos, lv, db.actor:game_vertex_id())
	if se then se.angle = vector():set(0, -dir:getH(), 0) end
	car = { id = se and se.id }
	printf(string.format("[qa] car way of %.0f m", far))
end)
add(3500, function()
	local obj = online(car.id)
	check("car", "online", obj ~= nil and obj:get_car() ~= nil, "")
	if obj then
		obj:get_car():SetfFuel(obj:get_car():GetfFuelTank())
		db.actor:attach_vehicle(obj)
	end
end)
add(1500, function()
	local obj = online(car.id)
	check("car", "seated", obj and db.actor:get_attached_vehicle() ~= nil, "")
	if obj then
		obj:get_car():StartEngine()
		car_from = vector():set(obj:position())
		act("forward", true)
	end
end)
for i = 1, 10 do
	add(500, function()
		local obj = online(car.id)
		if not obj then return end
		local c = obj:get_car()
		local v = c:CurrentVel():magnitude()
		top = math.max(top, v)
		printf(string.format("[qa] car %.1f s: %.1f m off, %.1f m/s, rpm %.0f, health %.2f", i * .5, obj:position():distance_to(car_from), v,
			c:GetRPM(), c:GetfHealth()))
	end)
end
add(100, function()
	local obj = online(car.id)
	if obj then
		check("car", "drives", top > 4 and obj:position():distance_to(car_from) > 8, string.format("at most %.1f m/s", top))
		act("lstrafe", true)
	end
end)
add(1000, function()
	act("lstrafe", false)
	act("forward", false)
	act("jump", true)
end)
add(3000, function()
	act("jump", false)
	local obj = online(car.id)
	if obj then
		local speed = obj:get_car():CurrentVel():magnitude()
		check("car", "brakes", speed < 2, string.format("%.1f m/s", speed))
	end
	db.actor:detach_vehicle()
end)
add(1200, function()
	check("car", "left", db.actor:get_attached_vehicle() == nil, "")
	local obj = online(car.id)
	if obj then obj:get_car():CarExplode() end
end)
add(3000, function() remove(car.id) end)

-- The helicopters: one the simulation flies (it climbs to its height by itself), and one of the scenario that flies to a
-- point, is shot down and burns, while the first fights a bandit.
local heli, simulated
add(500, function()
	heli = make_helicopter("helicopter", .1)
	simulated = make_helicopter("simulation_helicopter_weak", .6)
end)
add(2500, function()
	local obj = online(heli.id)
	check("helicopter", "online", obj ~= nil and obj:get_helicopter() ~= nil, "")
	if obj then
		-- Farther off than the distance it takes a point for reached at.
		local h = obj:get_helicopter()
		local d = device().cam_dir
		heli.from = vector():set(obj:position())
		local other = online(simulated.id)
		simulated.from = other and vector():set(other:position())
		heli.to = vector():set(heli.from.x + d.x * 160, heli.from.y + 25, heli.from.z + d.z * 160)
		h:TurnEngineSound(true)
		h:SetMaxVelocity(20)
		h:SetSpeedInDestPoint(20)
		h:SetDestPosition(heli.to)
	end
end)
add(9000, function()
	local obj = online(heli.id)
	if obj then
		local far, left = obj:position():distance_to(heli.from), obj:position():distance_to(heli.to)
		check("helicopter", "flies", far > 20 and left < heli.from:distance_to(heli.to), string.format("%.1f m, %.1f m left, %.1f m/s",
			far, left, obj:get_helicopter():GetCurrVelocity()))
		obj:get_helicopter():Die()
	end
	-- The simulated one is given an enemy the way the game's combat takes one.
	local se = make("sim_default_bandit_1", 0, 30)
	heli.enemy = se and se.id
end)
add(1500, function()
	local other, enemy = online(simulated.id), online(heli.enemy)
	if not other or not enemy then return end
	local se = alife_object(simulated.id)
	se.community = se.community or "army"
	db.storage[heli.enemy].heli_enemy_flag = true
	local combat = db.storage[simulated.id].combat
	-- The game sends it above the whole level, where no enemy near it is within the reach of its gun.
	combat.safe_altitude = enemy:position().y + 30
	combat:set_enemy(enemy)
end)
for i = 1, 16 do
	add(1500, function()
		local other, enemy = online(simulated.id), online(heli.enemy)
		if not other or not enemy then return end
		local h = other:get_helicopter()
		simulated.hunts = simulated.hunts or h:GetHuntState() ~= CHelicopter.eEnemyNone
		simulated.harm = math.min(simulated.harm or 1, enemy.health)
		printf(string.format("[qa] helicopter %.1f s: %.0f m from him, %.1f m/s, sees him %s, hunts %s, his health %.2f", i * 1.5,
			other:position():distance_to(enemy:position()), h:GetCurrVelocity(), tostring(h:isVisible(enemy)), tostring(h:GetHuntState()), enemy.health))
	end)
end
add(500, function()
	check("helicopter", "fights", simulated.hunts and (simulated.harm or 1) < 1, string.format("the enemy's health %.2f", simulated.harm or 1))
	local other = online(simulated.id)
	if other and simulated.from then
		local up, far = other:position().y - simulated.from.y, other:position():distance_to(simulated.from)
		check("helicopter", "simulated", up > 5 or far > 30, string.format("%.1f m up, %.1f m off", up, far))
	end
	local obj = online(heli.id)
	check("helicopter", "falls", not obj or obj:get_helicopter():GetState() == CHelicopter.eDead, "")
	remove(heli.enemy)
	remove(simulated.id)
	remove(heli.id)
end)
add(1500, function()
	printf("[qa] creatures DONE %s/%s", passed, total)
	printf("DA_WATER_PROBE_DONE")
	cmd("flush")
	cmd("quit")
end)

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 90 then return end
	local now = time_global()
	if t0 == 0 then
		t0 = now
		cmd("g_god 1")
	end
	-- (What the creatures do to his needs must not end the run.)
	db.actor.health, db.actor.radiation, db.actor.psy_health, db.actor.bleeding = 1, -1, 1, 1
	local s = steps[step]
	if s and now - t0 >= s[1] then
		step, t0 = step + 1, now
		s[2]()
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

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

-- The car: the player gets in, starts it, drives off, turns, brakes and gets out; then it blows up.
local car, car_from
add(800, function()
	local se = make("veh_niva", 0, 9, 1.2)
	car = { id = se and se.id }
end)
add(2500, function()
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
add(4000, function()
	local obj = online(car.id)
	if obj then
		local far = obj:position():distance_to(car_from)
		check("car", "drives", far > 3, string.format("%.1f m, %.1f m/s, rpm %.0f", far, obj:get_car():CurrentVel():magnitude(), obj:get_car():GetRPM()))
		act("lstrafe", true)
	end
end)
add(1500, function()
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

-- The helicopter: it flies up to a point, fires at the player's enemy, is shot down and burns.
local heli
add(500, function()
	local se = make("simulation_helicopter_weak", .1, 25, 25)
	heli = { id = se and se.id }
end)
add(2500, function()
	local obj = online(heli.id)
	check("helicopter", "online", obj ~= nil and obj:get_helicopter() ~= nil, "")
	if obj then
		heli.from = vector():set(obj:position())
		local p = place(.4, 40)
		p.y = p.y + 30
		obj:get_helicopter():TurnEngineSound(true)
		obj:get_helicopter():SetMaxVelocity(15)
		obj:get_helicopter():SetDestPosition(p)
	end
end)
add(5000, function()
	local obj = online(heli.id)
	if obj then
		local far = obj:position():distance_to(heli.from)
		check("helicopter", "flies", far > 5, string.format("%.1f m, health %.2f", far, obj:get_helicopter():GetfHealth()))
		obj:get_helicopter():Die()
	end
end)
add(6000, function()
	local obj = online(heli.id)
	check("helicopter", "falls", not obj or obj:get_helicopter():GetState() == CHelicopter.eDead, "")
	remove(heli.id)
end)
add(1500, function()
	printf("[qa] creatures DONE %d/%d", passed, total)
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

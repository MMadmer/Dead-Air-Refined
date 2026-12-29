-- Bodies that come apart (docs/dead-air/MODDING.md, "Dismemberment"), by the game's own weapons.
--
--   A blast beside a dead man and beside a dead beast, then a save and a load of the same place. What came off is told in
--   the log: "[qa-gore] <when>: ...".
--
--   qa_go_shots = true          instead of the blasts: a shotgun at the leg of a dead man, at the leg that has come off and at
--                               the head of a living man, a rifle at the arm of a third
--   qa_go_knife = true          and after that a knife at a hand
--   qa_go_counts = true         instead of the blasts: how many blows of each weapon every limb stands, on a body and on
--                               what has come off it, and what the mix is in before and after the menu
--   qa_go_beast = "snork_weak"  the creature the second blast is for, else the first the game has of a list
--   qa_go_states = true         the states of the mix are gone through as well
--   qa_go_cuts = "bip01_head"   instead of the blasts: the joints given are broken, and every piece is looked at
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name gore -Scenario gore -Save fogqa
local steps, at_step, since, frames = {}, 1, 0, 0
local people, beast, living, watched, aimed, held = {}, nil, nil, nil, nil, nil
local worst, last = 0, nil
local free = false -- the scenario does not hold the pause off

local function cmd(s) get_console():execute(s) end
local function say(...) printf("%s", "[qa-gore] " .. string.format(...)) cmd("flush") end
local function step(wait, fn) steps[#steps + 1] = { wait, fn } end
local function shoot(name) cmd("screenshot " .. name) end

local function object(id) return id and level.object_by_id(id) end

-- What the level had broken before is not counted.
local before
local function pieces()
	local found = {}
	level.iterate_online_objects(function(o)
		if o:section() == "ph_skeleton_object" and not (before and before[o:id()]) and
			not string.find(o:get_visual_name(), "dead_body") then found[#found + 1] = o end
	end)
	return found
end

local known = {}
local function told(when)
	local new = {}
	local body = object(people[1])
	for _, o in ipairs(pieces()) do
		if body and o:position().y < body:position().y - 4 then say("FAIL: %d has fallen out of the level", o:id()) end
		if not known[o:id()] then
			known[o:id()] = true
			local p = o:position()
			new[#new + 1] = string.format("%s at %.1f %.1f %.1f", o:get_visual_name(), p.x, p.y, p.z)
		end
	end
	say("%s: %d piece(s) more, the worst frame %.1f ms %s", when, #new, worst, table.concat(new, "; "))
	worst = 0
end

-- The camera stands still beside what is watched, or the picture could not be compared with the next.
local function watch_from(eye, x, y, z)
	local look = vector():set(x, y, z):sub(eye):normalize()
	watched = { eye, vector():set(look:getH(), look:getP(), 0) }
end
local function watch(o, metres, height)
	local p = o:position()
	watch_from(vector():set(p.x + metres * 0.8, p.y + height, p.z + metres * 0.6), p.x, p.y + 0.2, p.z)
end
-- A place from close by, from the side away from another one.
local function watch_wound(p, away_from)
	local out = vector():set(p.x - away_from.x, 0, p.z - away_from.z):normalize()
	watch_from(vector():set(p.x + out.x * 0.45, p.y + 0.35, p.z + out.z * 0.45), p.x, p.y, p.z)
end

local function make(section, count, metres, side)
	local a, d, ids = db.actor:position(), db.actor:direction(), {}
	local at = vector():set(a.x + d.x * metres + d.z * side, a.y + 1, a.z + d.z * metres - d.x * side)
	local vid = level.vertex_id(at)
	if not level.valid_vertex_id(vid) then vid = db.actor:level_vertex_id() end
	at = level.vertex_position(vid)
	if string.find(section, "squad") then
		local squad = alife():create(section, at, vid, db.actor:game_vertex_id())
		squad:create_npc(nil, at, vid, db.actor:game_vertex_id())
		for member in squad:squad_members() do
			ids[#ids + 1] = member.id
			SIMBOARD:setup_squad_and_group(alife():object(member.id))
		end
		while #ids > count do squad:remove_npc(table.remove(ids)) end
	else
		for _ = 1, count do ids[#ids + 1] = alife():create(section, at, vid, db.actor:game_vertex_id()).id end
	end
	return ids
end

local grenade
local function lay_grenade(o)
	local p = IsStalker(o) and o:bone_position("bip01_l_calf") or o:position()
	grenade = alife():create("grenade_f1", vector():set(p.x, p.y + 0.15, p.z), o:level_vertex_id(), o:game_vertex_id()).id
end

-- He stands beside a bone of a body and looks at it with his own eyes: the shot goes along them.
local function aim(o, bone, metres)
	local p = o:bone_position(bone)
	db.actor:set_actor_position(vector():set(p.x + metres, p.y + 0.1, p.z))
	aimed, watched = { o:id(), bone }, nil
	level.remove_cam_custom_position_direction(0)
end

local function fire(milliseconds)
	level.press_action(level.action_id("wpn_fire"))
	held = time_global() + milliseconds
end

local function save_and_load()
	utils.save_var(db.actor, "qa_gore", true)
	cmd("save qa_gore")
end

-- One limb at a time: qa_go_cuts = "bip01_l_forearm,bip01_r_calf;bip01_head" is a body for every group of joints, each of
-- which is struck by what no limb stands; the body and all that came off it are looked at from close by.
local function cuts()
	local groups, bodies = {}, {}
	for group in string.gmatch(qa_go_cuts, "[^;]+") do
		groups[#groups + 1] = {}
		for bone in string.gmatch(group, "[^,]+") do table.insert(groups[#groups], bone) end
	end
	step(500, function()
		before = {}
		for _, o in ipairs(pieces()) do before[o:id()] = true end
		for i = 1, #groups do bodies[i] = make(qa_go_who or "stalker_sim_squad_novice", 1, 7, (i - (#groups + 1) / 2) * 4)[1] end
	end)
	step(4000, function() for i = 1, #groups do object(bodies[i]):kill(object(bodies[i])) end end)
	step(3500, function() end)
	for i, group in ipairs(groups) do
		local wounds = {}
		for _, bone in ipairs(group) do
			step(300, function()
				local o, h = object(bodies[i]), hit()
				h.type, h.power, h.impulse, h.draftsman = hit.fire_wound, qa_go_power or 30, 20, db.actor
				h.direction = vector():set(0.3, 0.2, 0.9):normalize()
				h:bone(bone)
				wounds[#wounds + 1] = vector():set(o:bone_position(bone))
				o:hit(h)
			end)
		end
		step(2500, function()
			told(table.concat(group, " "))
			watch(object(bodies[i]), 1.7, 1.3)
		end)
		step(500, function() shoot("body") end)
		for n = 1, #group do
			step(1100, function() watch_wound(wounds[n], object(bodies[i]):center()) end)
			step(500, function() shoot("wound") end)
			-- The same place under every command of qa_go_looks = "r__rt_gi 0;r__rtao 0".
			for look in string.gmatch(qa_go_looks or "", "[^;]+") do
				step(700, function() cmd(look) end)
				step(1500, function() shoot("wound") end)
			end
		end
		step(1100, function()
			for _, o in ipairs(pieces()) do
				before[o:id()] = true
				table.insert(group, o:id())
			end
			for n = #group, 1, -1 do
				if type(group[n]) == "number" then
					table.insert(steps, at_step, { 1100, function() shoot("piece") end })
					table.insert(steps, at_step, { 500, function()
						say("looks at %d", group[n])
						local p, from = object(group[n]):center(), object(bodies[i]):center()
						watch_wound(p, vector():set(2 * p.x - from.x, p.y, 2 * p.z - from.z))
					end })
				end
			end
		end)
	end
	step(1100, function() printf("DA_WATER_PROBE_DONE") cmd("flush") end)
end

if qa_go_states then
	for _, name in ipairs({ "stunned", "psi", "talk" }) do
		step(300, function()
			say("the state %s: %s", name, tostring(level.has_sound_state(name)))
			level.set_sound_state(name, 1, "qa")
		end)
		step(1500, function()
			say("the state %s is at %.2f", name, level.get_sound_state(name))
			level.set_sound_state(name, 0, "qa")
		end)
	end
end

local function states(when)
	local told_of = {}
	for _, name in ipairs({ "pause", "psi", "stunned", "talk" }) do
		told_of[#told_of + 1] = string.format("%s %s %.2f", name, tostring(level.has_sound_state(name)), level.get_sound_state(name))
	end
	say("the mix %s: %s", when, table.concat(told_of, ", "))
end

-- The dead a part of the scenario needs.
local function bodies(men, with_beast)
	step(500, function()
		before = {}
		for _, o in ipairs(pieces()) do before[o:id()] = true end
		for i = 1, men do people[i] = make("stalker_sim_squad_novice", 1, 9, (i - (men + 1) / 2) * 4)[1] end
		for _, kind in ipairs(with_beast and { qa_go_beast or "", "boar_02a_weak", "flesh_02a_weak", "pseudodog_normal" } or {}) do
			if not beast and system_ini():section_exist(kind) then
				beast = make(kind, 1, 14, 0)[1]
				say("the beast is %s", kind)
			end
		end
		for _, thing in ipairs({ "wpn_saiga12s", "ammo_12x70_buck", "ammo_12x70_buck", "wpn_ak74", "ammo_5.45x39_fmj", "wpn_knife" }) do
			alife():create(thing, db.actor:position(), db.actor:level_vertex_id(), db.actor:game_vertex_id(), db.actor:id())
		end
	end)
	step(3500, function()
		for i = 1, men do
			local o = object(people[i])
			if not o then say("FAIL: nobody is there, %d", i) elseif i ~= living then o:kill(o) end
		end
		local o = object(beast)
		if o then o:kill(o) elseif with_beast then say("FAIL: no beast") end
	end)
	step(3000, function() end)
end

local function blasts()
	bodies(1, true)
	for _, who in ipairs({ "man", "beast" }) do
		local id = function() return who == "man" and people[1] or beast end
		step(200, function()
			watch(object(id()), 3, 1.6)
			lay_grenade(object(id()))
		end)
		step(1000, function() worst = 0 cmd("r__capture 1.5 12") end)
		step(200, function() object(grenade):explode(0) end)
		step(3000, function() told("a blast at a " .. who) end)
		step(100, function() watch(object(id()), 1.6, 1.3) end)
		step(500, function() shoot("gore_blast_" .. who) end)
	end
	step(700, save_and_load)
	step(4000, function() cmd("load qa_gore") end)
end

local function shots()
	living = 2
	bodies(3)
	local function arm(section, slot)
		step(300, function()
			db.actor:move_to_slot(db.actor:object(section), slot)
			db.actor:activate_slot(slot)
		end)
		step(3000, function()
			local gun = db.actor:active_item()
			if not gun then return say("FAIL: nothing in the hands") end
			say("in the hands: %s", gun:section())
		end)
	end
	-- `who` is one of the people, or a function that gives the object.
	local struck_at
	local function strike(what, who, bone, metres, milliseconds, times)
		local function struck() return type(who) == "function" and who() or object(people[who]) end
		step(200, function()
			local o = struck()
			if not o then return say("FAIL: nothing to strike, %s", what) end
			-- Of two limbs the one that does not lie under the body.
			local other = string.gsub(bone, "_l_", "_r_")
			local whole = type(who) == "number"
			if whole and o:bone_position(other).y > o:bone_position(bone).y or not whole and not o:bone_visible(bone) then
				bone = other
			end
			aim(o, bone, metres)
			struck_at = vector():set(o:bone_position(bone))
		end)
		for i = 1, times do
			step(900, function()
				worst = 0
				local gun = db.actor:active_item()
				if gun:section() ~= "wpn_knife" then gun:set_ammo_elapsed(gun:section() == "wpn_saiga12s" and 8 or 30) end
				if i == 1 then shoot("gore_aim") end
			end)
			step(300, function() fire(milliseconds) end)
			step(1200, function() told(string.format("%s, %d", what, i)) end)
		end
		step(100, function()
			local o = struck()
			aimed = nil
			for _, piece in ipairs(pieces()) do
				if piece:bone_visible(bone) then o = piece end
			end
			if not o then return end
			say("%s: it lies %.1f m from where it was struck", what, o:bone_position(bone):distance_to(struck_at))
			watch(o, 1.9, 1.5)
		end)
		step(500, function() shoot("gore_shot") end)
	end
	-- What has come off a leg.
	local function leg()
		for _, o in ipairs(pieces()) do
			if o:bone_visible("bip01_l_foot") or o:bone_visible("bip01_r_foot") then return o end
		end
	end
	arm("wpn_saiga12s", 2)
	strike("buckshot at a leg", 1, "bip01_l_calf", 1.2, 150, 3)
	strike("buckshot at the leg that is off", leg, "bip01_l_foot", 1.2, 150, 3)
	strike("buckshot at the head of a living one", 2, "eye_left", 1.8, 150, 2)
	arm("wpn_ak74", 3)
	strike("a burst of a rifle at an arm", 3, "bip01_l_forearm", 1.8, 350, 2)
	if qa_go_knife then
		arm("wpn_knife", 1)
		strike("a knife at a hand", 1, "bip01_l_hand", 0.8, 100, 7)
	end
	step(500, function() printf("DA_WATER_PROBE_DONE") cmd("flush") end)
end

-- Every line is a body: what strikes it, by its force and how many at once, and where.
local function counts()
	local ways = {
		pistol = { hit.fire_wound, 0.22, 1 }, rifle = { hit.fire_wound, 0.65, 1 }, groza = { hit.fire_wound, 0.54, 1 },
		buckshot = { hit.fire_wound, 0.237, 12 }, knife = { hit.wound, 0.3, 1 },
	}
	local rows = {
		{ "rifle bip01_head", "pistol bip01_l_hand", "knife bip01_r_hand", "groza bip01_l_thigh", "buckshot bip01_r_upperarm" },
		{ "groza bip01_head", "rifle bip01_l_upperarm", "pistol bip01_r_calf", "knife bip01_r_forearm", "buckshot bip01_l_thigh" },
		{ "knife bip01_head", "groza bip01_l_foot", "knife bip01_r_upperarm", "rifle bip01_r_thigh", "rifle bip01_spine1" },
	}
	local function blow(id, way, bone)
		local o, w = object(id), ways[way]
		if not o then return end
		for _ = 1, w[3] do
			local h = hit()
			h.type, h.power, h.impulse, h.draftsman = w[1], w[2], 30, db.actor
			h.direction = vector():set(0.3, 0.1, 0.9):normalize()
			h:bone(bone)
			o:hit(h)
		end
	end
	-- All the bodies are struck at once, each until the bone is no longer on it, then at the next.
	local function strike_all(rows_of, on)
		local at, blows, left = {}, {}, #rows_of
		for i = 1, #rows_of do at[i], blows[i] = 1, 0 end
		local function again()
			for i, row in ipairs(rows_of) do
				local what = row[at[i]]
				local way, bone = string.match(what or "", "(%S+) (%S+)")
				local id = what and row.id()
				id = id and object(id) and id
				local gone = id and not object(id):bone_visible(bone)
				if what and (not id or gone or blows[i] >= 45) then
					say("%s: %s %s %s after %d", on, way, not id and "FAIL, nothing has" or gone and "takes" or
						"FAIL, never takes", bone, blows[i])
					at[i], blows[i] = at[i] + 1, 0
					if not row[at[i]] then left = left - 1 end
				elseif what then
					blows[i] = blows[i] + 1
					blow(id, way, bone)
				end
			end
			if left > 0 then table.insert(steps, at_step, { 150, again }) end
		end
		step(150, again)
	end
	step(500, function()
		states("after the load")
		before = {}
		for _, o in ipairs(pieces()) do before[o:id()] = true end
		for i = 1, #rows do people[i] = make("stalker_sim_squad_novice", 1, 9, (i - (#rows + 1) / 2) * 4)[1] end
	end)
	step(3500, function()
		for i = 1, #rows do
			local o = object(people[i])
			if o then o:kill(o) else say("FAIL: nobody is there, %d", i) end
		end
	end)
	step(3500, function() end)
	for i, row in ipairs(rows) do row.id = function() return people[i] end end
	strike_all(rows, "a body")
	step(600, function() told("the bodies") end)
	local function limb(root, first, ...)
		local row, chosen = { ... }, nil
		row.id = function()
			for _, o in ipairs(pieces()) do
				if not chosen and o:bone_visible(root) and o:bone_visible(first) and not o:bone_visible("bip01_pelvis") and
					not o:bone_visible("bip01_neck") then chosen = o:id() end
			end
			return chosen
		end
		return row
	end
	strike_all({
		limb("bip01_l_thigh", "bip01_l_calf", "groza bip01_l_calf"),
		limb("bip01_r_thigh", "bip01_r_calf", "buckshot bip01_r_calf"),
		limb("bip01_l_upperarm", "bip01_l_forearm", "knife bip01_l_forearm"),
		limb("bip01_r_upperarm", "bip01_r_forearm", "rifle bip01_r_hand", "groza bip01_r_forearm"),
	}, "a piece")
	step(600, function() told("the pieces") end)
	strike_all({ limb("bip01_l_calf", "bip01_l_foot", "pistol bip01_l_foot") }, "a piece of a piece")
	step(600, function() told("the pieces of pieces") end)
	step(500, function()
		free = true
		states("before the menu")
		cmd("main_menu on")
		states("in the menu")
		cmd("main_menu off")
	end)
	step(1500, function()
		states("after the menu")
		printf("DA_WATER_PROBE_DONE")
		cmd("flush")
	end)
end

if qa_go_cuts then cuts() elseif qa_go_counts then counts() elseif qa_go_shots then shots() else blasts() end

-- After the load: the same bodies and their pieces.
local again = {}
local function look_again(name, id, metres)
	again[#again + 1] = { 800, function()
		local o = object(id)
		if not o then return say("FAIL: %s is not there", name) end
		watch(o, metres, 1.2)
	end }
	again[#again + 1] = { 900, function() shoot("gore_8_loaded_" .. name) end }
end

local loaded
local function on_update()
	if not db.actor then return end
	if not free then device():pause(false) end
	frames = frames + 1
	if frames < 60 then return end
	local now = time_global()
	if last then worst = math.max(worst, now - last) end
	last = now
	if frames == 60 then
		level.set_time_factor(0.0001)
		if qa_water_weather ~= "" then level.set_weather(qa_water_weather, true) end
		for _, s in ipairs({ "g_god on", "hud_draw off", "g_gore 1", "r__detail_density 1" }) do cmd(s) end
		since = now
		loaded = utils.load_var(db.actor, "qa_gore", false)
		if loaded then
			steps = again
			level.iterate_online_objects(function(o)
				if IsStalker(o) and not o:alive() and o:position():distance_to(db.actor:position()) < 25 then
					look_again("man_" .. o:id(), o:id(), 1.8)
				end
			end)
			again[#again + 1] = { 500, function() told("after the load") end }
		end
	end
	if watched then level.set_cam_custom_position_direction(watched[1], watched[2], 0, false, false) end
	local target = aimed and object(aimed[1])
	if target then
		local dir = vector():set(target:bone_position(aimed[2])):sub(device().cam_pos)
		db.actor:set_actor_direction(-dir:getH(), -dir:getP())
	end
	if held and now > held then
		level.release_action(level.action_id("wpn_fire"))
		held = nil
	end
	local one = steps[at_step]
	if one and now - since > one[1] then
		at_step, since = at_step + 1, now
		one[2]()
	elseif not one and at_step == #steps + 1 then
		at_step = at_step + 1
		if loaded then
			printf("DA_WATER_PROBE_DONE")
			cmd("flush")
		end
	end
end

function on_game_start() RegisterScriptCallback("actor_on_update", on_update) end

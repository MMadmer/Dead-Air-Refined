-- The kills with a knife: a man is stood on free ground, the player comes to him from a side and strikes; pictures are taken
-- along the motion, and the log says which kill it was and what became of the man.
--
--   qa_kk_at = "x,y,z"            the free ground
--   qa_kk_man = "sim_default_stalker_1"   who is spawned there
--   qa_kk_ways = "behind,front"   where the player comes from: behind, front, left, right; one man for each
--                                 (behind_old: from behind, by a plain lethal hit to the head, without the kill)
--   qa_kk_crouch = 0              1: he comes squatting, the key held
--   qa_kk_witness = 0             metres: another man stands so far ahead of him, his back to both; what he notices is told
--   qa_kk_key = 0                 1: the quick strike by its key, that Send-HiddenDesktopKey presses at the picture before
--   qa_kk_hands = 1               the slot of what is in his hands
--   qa_kk_low = 0                 1: the man squats
--   qa_kk_alert = 0               1: he is ready to fight
--   qa_kk_far = 1.3               metres between the two when he strikes
--   qa_kk_shots = 6               pictures of a motion
--   qa_kk_every = 330             milliseconds between them
--   qa_kk_slow = 0.12             the time runs so slowly while they are taken
--   qa_kk_proof = 0               1: nothing kills him
--   qa_kk_anim = "prisoner_0_sit_idle_0"    the motion he is in: this one sits
--   qa_kk_bones = 0               1: how high his neck, his hips and a knee of his are, all along
--   qa_kk_view = 1|2              1: his own eyes, 2: from aside (the bodies)
--   qa_kk_says = "effects_list blood"   a command of the console with each picture
--   qa_kk_from = 80, qa_kk_away = 1.9   that view: degrees to the right of the way he looks, metres
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name kills -Scenario knife_kills -WindowShots -Globals 'qa_kk_at = "..."'
local stage, t0, frames, way, shots, ways, man, spot, last, told, aside = "boot", 0, 0, 0, 0, {}, nil, nil, nil, 0
local headings = { behind = 0, front = 180, left = 90, right = -90 }
local born, witness, noticed, told
local function cmd(s) get_console():execute(s) end
local function say(s) printf(s) cmd("flush") end

local function next_man(ahead)
	local there = vector():set(spot.x, spot.y, spot.z + (ahead or 0))
	return alife():create(qa_kk_man or "sim_default_stalker_1", there, level.vertex_id(there), db.actor:game_vertex_id()).id
end

local function notices()
	local he = witness and level.object_by_id(witness)
	if not he then return end
	local danger, enemy = he:best_danger(), he:best_enemy()
	local by = danger and danger:object()
	local what = danger and string.format("danger %d, perceived %d, of %s, %.1f m from the kill", danger:type(), danger:perceive_type(),
		by and by:name() or "nobody", danger:position():distance_to(spot)) or enemy and "enemy " .. enemy:name() or he:see(db.actor) and "sees the player" or "nothing"
	if what ~= noticed then
		noticed = what
		say("[qa] the witness notices: " .. what)
	end
end

-- The player stands on the side of the man he is told, however that one has turned, and looks at him.
local function place()
	local at, ahead = man:position(), man:direction()
	local h = math.atan2(ahead.x, ahead.z) + math.rad(headings[ways[way]:gsub("_old", "")])
	local far = qa_kk_far or 1.3
	db.actor:set_actor_position(vector():set(at.x - math.sin(h) * far, at.y + 0.05, at.z - math.cos(h) * far))
	db.actor:set_actor_direction(h, 0)
end

local function release(id)
	local he = id and alife():object(id)
	if he then alife():release(he, true) end
end

local function keep()
	if not man:alive() then return end
	man:set_dest_level_vertex_id(level.vertex_id(spot))
	-- Only who is in danger squats.
	man:set_mental_state((qa_kk_alert == 1 or qa_kk_low == 1) and anim.danger or anim.free)
	man:set_body_state(qa_kk_low == 1 and move.crouch or move.standing)
	man:set_movement_type(move.stand)
	if qa_kk_anim and man:animation_count() == 0 then man:add_animation(qa_kk_anim, true, false) end
	man:set_sight(look.direction, vector():set(0, 0, 1), 0)
end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 60 then return end
	local now = time_global()
	if qa_kk_crouch == 1 and stage ~= "boot" and stage ~= "settle" then level.hold_action(key_bindings.kCROUCH) end
	local function go(s) stage, t0 = s, now end
	if stage == "boot" then
		cmd("g_god on")
		cmd("ui_lessons 0")
		cmd("parkour_dbg 1")
		if (qa_kk_view or 1) == 2 then cmd("cam_2") level.press_action(key_bindings.kCAM_2) end
		local x, y, z = string.match(qa_kk_at, "([^,]+),([^,]+),([^,]+)")
		db.actor:set_actor_position(vector():set(tonumber(x), tonumber(y) + 0.3, tonumber(z)))
		for w in string.gmatch(qa_kk_ways or "behind,front,left,right", "[%a_]+") do ways[#ways + 1] = w end
		local knife = db.actor:item_in_slot(1)
		if not knife then
			alife():create("wpn_knife", db.actor:position(), db.actor:level_vertex_id(), db.actor:game_vertex_id(), 0)
		end
		go("settle")
	elseif stage == "settle" and now - t0 > 3000 then
		spot = vector():set(db.actor:position())
		local mask = db.actor:item_in_slot(12)
		if mask then db.actor:move_to_ruck(mask) end
		local knife = db.actor:item_in_slot(1)
		if not knife and db.actor:object("wpn_knife") then db.actor:move_to_slot(db.actor:object("wpn_knife"), 1) end
		db.actor:activate_slot(qa_kk_hands or 1)
		go("next")
	elseif stage == "next" and now - t0 > 1500 then
		way = way + 1
		if not ways[way] then
			say("DA_WATER_PROBE_DONE")
			go("done")
			return
		end
		db.actor:set_actor_position(vector():set(spot.x, spot.y + 0.05, spot.z - 4))
		born = next_man()
		if qa_kk_witness then witness = next_man(qa_kk_witness) end
		go("come")
	elseif stage == "come" then
		man = level.object_by_id(born)
		if not man or not man:alive() or now - t0 < 1000 then
			if now - t0 > 9000 then say("[qa] nobody has come") go("next") end
			return
		end
		man:script(true, "qa")
		say(string.format("[qa] %s: %s, knife %s", ways[way], man:name(), tostring(db.actor:active_item() and db.actor:active_item():section())))
		man:set_npc_position(spot)
		man:movement_enabled(false)
		if qa_kk_proof == 1 then
			-- The logic of the game would take it back at its next update.
			stalker_generic.update_invulnerability = function() end
			man:invulnerable(true)
		end
		if witness then
			level.object_by_id(witness):script(true, "qa")
			level.object_by_id(witness):set_npc_position(vector():set(spot.x, spot.y, spot.z + qa_kk_witness))
		end
		if qa_kk_crouch == 1 then level.press_action(key_bindings.kCROUCH) end
		go("stand")
	elseif stage == "stand" then
		keep()
		local he = witness and level.object_by_id(witness)
		if he then
			he:set_mental_state(anim.free)
			he:set_movement_type(move.stand)
			he:set_sight(look.direction, vector():set(0, 0, 1), 0)
		end
		if now - t0 > 1200 then
			place()
			noticed = nil
			notices()
			go("before")
		end
	elseif stage == "before" then
		keep()
		place()
		if now - t0 < 500 then return end
		say(string.format("[qa] SHOT %02d_%s_0", way, ways[way]))
		go("strike")
	elseif stage == "strike" then
		if now - t0 <= (qa_kk_key == 1 and 4000 or 200) and man:alive() then
			keep()
			return
		end
		say(string.format("[qa] the eye is %.2f high", device().cam_pos.y - db.actor:position().y))
		if string.find(ways[way], "_old") then
			local h = hit()
			h.draftsman, h.type, h.power, h.impulse = db.actor, hit.wound, 100, 4
			h.direction = db.actor:direction()
			h:bone("bip01_head")
			man:hit(h)
		elseif qa_kk_key ~= 1 then
			level.press_action(key_bindings.kWPN_ZOOM)
			level.release_action(key_bindings.kWPN_ZOOM)
		end
		if qa_kk_view == 2 then
			local d = db.actor:direction()
			aside = math.atan2(d.x, d.z) + math.rad(qa_kk_from or 80)
		end
		shots = 0
		if (qa_kk_shots or 6) > 0 then cmd("time_factor " .. (qa_kk_slow or 0.12)) end
		go("kill")
	elseif stage == "kill" then
		notices()
		if aside then
			local neck, away = man:bone_position("bip01_neck"), qa_kk_away or 1.9
			local eye = vector():set(neck.x + math.sin(aside) * away, math.max(neck.y, spot.y + 0.7) + 0.25, neck.z + math.cos(aside) * away)
			local to = vector():set(neck):sub(eye)
			level.set_cam_custom_position_direction(eye, vector():set(to:getH(), to:getP(), 0), 0, false, false)
		end
		if shots < (qa_kk_shots or 6) and now - t0 > shots * (qa_kk_every or 330) + 60 then
			shots = shots + 1
			if shots == (qa_kk_shots or 6) then last = now end
			local eye, neck = device().cam_pos, man:bone_position("bip01_neck")
			local d, hips = device().cam_dir, man:bone_position("bip01_pelvis")
			local function told_of(what, at) return string.format("%s %.3f %.3f %.3f", what, at.x - spot.x, at.y - spot.y, at.z - spot.z) end
			say(string.format("[qa] %d ms, his neck %.2f from the eye, alive %s; %s, %s, %s, look %.3f %.3f %.3f", now - t0, eye:distance_to(neck),
				tostring(man:alive()), told_of("eye", eye), told_of("neck", neck), told_of("hips", hips), d.x, d.y, d.z))
			if qa_kk_says then cmd(qa_kk_says) end
			say(string.format("[qa] SHOT %02d_%s_%d", way, ways[way], shots))
		end
		if qa_kk_bones == 1 and now - (told or 0) >= 50 then
			told = now
			local ground = spot.y
			say(string.format("[qa] bones %4d ms: neck %.2f, hips %.2f, knee %.2f, alive %s", now - t0, man:bone_position("bip01_neck").y - ground,
				man:bone_position("bip01_pelvis").y - ground, man:bone_position("bip01_l_calf").y - ground, tostring(man:alive())))
		end
		if last and now - last > 60 then
			cmd("time_factor 1")
			last = nil
		end
		if now - t0 > 3600 then
			if aside then level.remove_cam_custom_position_direction() aside = nil end
			local p = db.actor:position()
			say(string.format("[qa] %s ends, alive %s, player at %.2f %.2f %.2f, health %.2f", ways[way], tostring(man:alive()), p.x - spot.x,
				p.y - spot.y, p.z - spot.z, db.actor.health))
			say(string.format("[qa] the eye is %.2f high, the witness: %s", device().cam_pos.y - p.y, tostring(noticed)))
			if qa_kk_witness then
				release(born)
				release(witness)
				witness = nil
			end
			go("next")
		end
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

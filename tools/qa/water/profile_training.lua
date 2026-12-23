-- What the profile of the Release program is made from (tools/build/train_profile.ps1): the game at its ordinary work, a
-- little of everything in two minutes. The save's own view, two squads that meet beside the player, a sprint over the
-- level (streaming, grass, zones, sounds), the inventory opened and closed, a save. Nothing is measured here.
-- Header globals: qa_train_ms = { view, fight, run } in milliseconds.
local c = get_console()
local stage, t0, frames, heading, pos

local function cmd(s) c:execute(s) end

local function next_stage(name, now)
	printf("[qa] training: %s", name)
	stage, t0 = name, now
end

-- A squad on the level vertex nearest to a point of the player's view.
local function spawn_squad(section, ahead, aside)
	local me, dir = db.actor:position(), device().cam_dir
	local at = vector():set(me.x + dir.x * ahead - dir.z * aside, me.y, me.z + dir.z * ahead + dir.x * aside)
	local vid = level.vertex_id(at)
	if not vid or vid >= 4294967295 then vid = db.actor:level_vertex_id() end
	local place, gv = level.vertex_position(vid), db.actor:game_vertex_id()
	local squad = alife():create(section, place, vid, gv)
	if not squad then return end
	squad:create_npc(nil, place, vid, gv)
	for member in squad:squad_members() do
		SIMBOARD:setup_squad_and_group(alife():object(member.id))
	end
end

local function sprint(now)
	local step = 7 * math.min(device().time_delta, 100) / 1000
	local want = vector():set(pos.x - math.sin(heading) * step, pos.y, pos.z + math.cos(heading) * step)
	local vid = level.vertex_id(want)
	local ground = vid and vid < 4294967295 and level.vertex_position(vid)
	-- A node far off the straight line means the way is blocked: turn instead.
	if ground and math.abs(ground.x - want.x) + math.abs(ground.z - want.z) < 1.5 then
		pos = vector():set(want.x, ground.y, want.z)
		db.actor:set_actor_position(pos)
	else
		heading = heading + math.pi / 2
	end
end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 60 then return end
	local now = time_global()
	local times = qa_train_ms or { 15000, 30000, 25000 }

	if stage == "wait" then
		cmd("g_god on")
		next_stage("view", now)
	elseif stage == "view" and now - t0 > times[1] then
		for _, squad in ipairs({ { "bandit_sim_squad_advanced", 25, 12 }, { "stalker_sim_squad_advanced", 25, -12 } }) do
			local ok, why = pcall(spawn_squad, unpack(squad))
			if not ok then printf("[qa] training: no squad %s: %s", squad[1], tostring(why)) end
		end
		next_stage("fight", now)
	elseif stage == "fight" and now - t0 > times[2] then
		heading, pos = db.actor:direction():getH(), db.actor:position()
		next_stage("run", now)
	elseif stage == "run" then
		sprint(now)
		if now - t0 > times[3] then
			get_hud():ShowActorMenu()
			next_stage("inventory", now)
		end
	elseif stage == "inventory" and now - t0 > 4000 then
		get_hud():HideActorMenu()
		cmd("save profile_training")
		next_stage("save", now)
	elseif stage == "save" and now - t0 > 6000 then
		-- No marker for the probe: the counters are written as the process ends by itself.
		printf("[qa] training: done")
		stage = "end"
		cmd("quit")
	end
end

function on_game_start()
	stage, t0, frames = "wait", 0, 0
	RegisterScriptCallback("actor_on_update", on_update)
end

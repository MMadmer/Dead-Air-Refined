-- Effects side by side: boards of eight, each played in front of the camera and shot, early and settled
-- (tools\qa\stand\Invoke-Stand.ps1 -Scenario effects -Save qa_meadow -Tga). qa_effects_boards replaces the boards below; the
-- shots come in their order. After them, how long a frame takes with qa_effects_crowd (none by default) of the
-- smokes of a campfire around the camera. qa_effects_far is how far the first row stands, 9 metres by default,
-- qa_effects_up lifts them (qa_effects_ground = true: off the ground below them, not off the camera's height). qa_effects_shots are the times of the shots of a board, { 250, 1500 } milliseconds by default,
-- more than a second apart, or a list of such lists, one a board; qa_effects_stop is when its effects are told to stop, after the last shot by default.
local boards = qa_effects_boards or {
	{ "explosions\\expl_benzin_00", "amik\\explosion\\explosion_f1", "explosions\\expl_car", "explosions\\campfire_no_flame",
	  "destroy_fx\\destroy_wood_00", "destroy_fx\\destroy_el_box", "monsters\\bloodsucker_step", "hit_fx\\hit_ground_01" },
	{ "zones\\zone_electra_idle", "zones\\zone_acidic_idle", "zones\\zone_thermal_idle", "zones\\zone_steam_idle",
	  "zones_mine\\zone_gravity_mine_idle_strong", "static\\fire_distort", "artefact\\af_thermal_idle", "anomaly2\\anomaly_teleport" },
	{ "hit_fx\\hit_flesh_01", "hit_fx\\hit_concrete_01", "hit_fx\\hit_glass_01", "weapons\\762x39",
	  "a_ufp_particles\\gas_grenade", "a_ufp_particles\\flame_grenade", "nature\\tornado_01", "static\\net_base_green" },
	{ "zones_mine\\zone_gravity_mine_hit_strong", "zones_mine\\zone_acidic_mine_hit", "vehiclefx\\exhaust_kamaz", "damage_fx\\burn_creatures",
	  "environment_nature\\tree_leaves_falling_01", "monsters\\polter_black_idle", "industrial_particles\\weapon_smoke", "anomaly2\\anomaly_studen" },
}
local crowd, near, up = qa_effects_crowd or 0, qa_effects_far or 9, qa_effects_up or 0
local shots_of = qa_effects_shots or { 250, 1500 }
local shots = shots_of
local stops = qa_effects_stop or math.huge

local stage, frames, t0, board, shot, fps_frames = 0, 0, 0, 0, 0, 0
local playing = {}

local function cmd(s) get_console():execute(s) end
local function shoot(on) cmd("r__screenshot_every " .. (on and 1 or 0)) end

local function spot(i)
	local p, d = device().cam_pos, device().cam_dir
	local far, side = near + math.floor(i / 4) * 5, (i % 4 - 1.5) * near * 0.36
	local at = vector():set(p.x + d.x * far + d.z * side, p.y - 1.2 + up + math.floor(i / 4) * 0.4, p.z + d.z * far - d.x * side)
	if qa_effects_ground then at.y = level.vertex_position(level.vertex_id(at)).y + up end
	return at
end

local function play(name, at)
	local one = particles_object(name)
	one:play_at_pos(at)
	playing[#playing + 1] = one
end

local function stop_all()
	for _, one in ipairs(playing) do if one:playing() then one:stop_deffered() end end
	playing = {}
end

local function on_update()
	if not db.actor then return end
	frames = frames + 1
	if frames == 1 then
		level.set_time_factor(0.0001)
		cmd("env_time_pin " .. (qa_env_pin or "12:00"))
		cmd("hud_weapon 0")
		cmd("r2_tonemap_adaptation 10")
		cmd("wind_seed 1833.7")
	elseif frames == 2 and qa_water_weather then
		level.set_weather(qa_water_weather, true)
	elseif frames == 119 then
		local p, d = device().cam_pos, device().cam_dir
		printf(string.format("[qa] the camera is at %.2f, %.2f, %.2f and looks %.3f, %.3f, %.3f", p.x, p.y, p.z, d.x, d.y, d.z))
	end
	if frames < 120 then return end
	local now = time_global()
	if stage == 0 then
		board = board + 1
		if not boards[board] then
			for i = 1, crowd do
				local turn, far, p = i * 2.4, 4 + i % 24, device().cam_pos
				play("explosions\\campfire_no_flame", vector():set(p.x + math.cos(turn) * far, p.y - 1.4, p.z + math.sin(turn) * far))
			end
			stage, t0 = 5, now
			return
		end
		if type(shots_of[1]) == "table" then shots = shots_of[board] end
		for i, name in ipairs(boards[board]) do play(name, spot(i - 1)) end
		stage, t0, shot = 1, now, 0
	elseif stage == 1 then
		shoot(false)
		if now - t0 >= stops or shot == #shots then stop_all() end
		if shot < #shots and now - t0 > shots[shot + 1] then -- a shot is named by its second
			shot = shot + 1
			shoot(true)
		elseif shot == #shots and now - t0 > shots[shot] + 1500 then
			stage = 0
		end
	elseif stage == 5 and now - t0 > 6000 then
		fps_frames, t0, stage = 0, now, 6
	elseif stage == 6 then
		fps_frames = fps_frames + 1
		if now - t0 > 8000 then
			printf(string.format("[qa] FPS %.1f over %d frames", fps_frames * 1000 / (now - t0), fps_frames))
			printf("DA_WATER_PROBE_DONE")
			cmd("flush")
			stage = 7
		end
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

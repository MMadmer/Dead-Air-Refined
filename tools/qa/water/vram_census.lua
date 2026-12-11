-- What holds the video memory (r__vram_census): the census is written into the log once the level and its ray traced
-- scene have settled. The place is shot once (its grass), then a dark room - the cellar of Cordon's rookie village - both
-- ways with the traced effects, without them (the screen-space reflections), without the screen-space reflections and
-- without the stock metals' hue (00..08, with -Tga).
--
--   tools\qa\dx12\Invoke-Dx12Stand.ps1 -Name vram -Scenario vram_census -ExtraArgs '-r6 -prefetch -always_active' -Tga
local stage, t0, frames, shot = 0, 0, 0, 0
local CONFIGS = {
	{},
	{ "r__rt_reflections 0", "r__rt_gi 0", "r__rt_shadows 0", "r__rtao 0" },
	{ "r__ssr 0" },
	{ "r__ssr 2", "r__pbr_metal 0" },
}
-- The cellar (tools\qa\water\dry_under.lua): feet on its floor, each configuration looked at both ways.
local CELLAR = { -238.9, -24.75, -134.5 }
local SHOTS = { { cmds = {} } }
for i, c in ipairs(CONFIGS) do
	SHOTS[#SHOTS + 1] = { cmds = c, dir = 0, pos = i == 1 and CELLAR or nil }
	SHOTS[#SHOTS + 1] = { cmds = {}, dir = math.pi }
end

local function cmd(s) get_console():execute(s) end

local function on_update()
	if not db.actor then return end
	frames = frames + 1
	if qa_tga and frames == 1 then
		level.set_time_factor(0.0001)
		local _, _, _, h, mi = game.get_game_time():get(0, 0, 0, 0, 0, 0, 0)
		cmd("env_time_pin " .. (qa_env_pin or string.format("%d:%02d:00", h, mi - mi % 10)))
	end
	if frames < 120 then return end
	local now = time_global()
	if stage == 0 then
		t0 = now stage = 1
	elseif stage == 1 and now - t0 > 25000 then
		-- Two whole turns over eight seconds first, so the census tells what the place never draws from what lay behind.
		t0 = now stage = 4
	elseif stage == 4 then
		local turn = (now - t0) / 8000
		if turn < 1 then
			db.actor:set_actor_direction(turn * 4 * math.pi)
			return
		end
		get_console():execute("r__vram_census")
		t0 = now stage = 2
	elseif stage == 2 and now - t0 > 75000 then
		-- Again once the ray traced passes compiled and their scene was built.
		get_console():execute("r__vram_census")
		t0 = now stage = 3
	elseif stage == 3 and now - t0 > 3000 then
		shot = shot + 1
		if not qa_tga or shot > #SHOTS then
			printf("DA_WATER_PROBE_DONE")
			cmd("flush")
			stage = 9
			return
		end
		local S = SHOTS[shot]
		for _, c in ipairs(S.cmds) do cmd(c) end
		if S.pos then db.actor:set_actor_position(vector():set(S.pos[1], S.pos[2], S.pos[3])) end
		if S.dir then db.actor:set_actor_direction(S.dir) end
		t0 = now stage = 5
	elseif stage == 5 and now - t0 > 2500 then
		local p = device().cam_pos
		printf(string.format("[qa] vram shot %d at %.1f %.1f %.1f: %s", shot, p.x, p.y, p.z, table.concat(SHOTS[shot].cmds, "; ")))
		cmd("r__screenshot_every 1")
		stage = 6
	elseif stage == 6 then
		cmd("r__screenshot_every 0")
		t0 = now stage = 3
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

-- Copyright (c) 2026 Grizzly
-- Released under the MIT licence, see License.txt

-- The options applied in a running level (tools\qa\Run-WaterQa.ps1 -Scenario settings_apply). A restart nothing asks
-- for makes no reset, one of the grass, the sharpness or the volumetric light neither; every other step names in the log
-- what it was made for ("*** RESET"). No step may raise the loading screen. Each step prints the longest frames of its
-- first second and a half; a run that hangs or crashes never prints the last marker.
-- qa_apply_shots = true takes the first four frames after each step (r__screenshot_every).
local c = get_console()
local traced = { "r__rtao", "r__rt_gi", "r__rt_shadows", "r__rt_reflections" }
local function rays(on)
	local cmds = {}
	for _, name in ipairs(traced) do cmds[#cmds + 1] = name .. " " .. on end
	return cmds
end
local steps = {
	{ "nothing", {} },
	{ "sharpness", { "r__upscale_sharpness 0.4", "r2_volumetric_lights 0" } },
	{ "grass height", { "r__detail_height 1.3" } },
	{ "grass density", { "r__detail_density 0.3" } },
	{ "grass radius", { "r__detail_radius 120" } },
	{ "rays off", rays(0) },
	{ "rays on", rays(1) },
	{ "vignette", { "r2_vignette " .. (c:get_integer("r2_vignette") == 1 and 0 or 1) } },
	{ "vignette back", { "r2_vignette " .. c:get_integer("r2_vignette") } },
	{ "shadow map", { "r2_smap_size 1536" } },
	{ "fsr", { "r__fsr st_fsr_quality" } },
	{ "fsr and its frames", { "r__framegen st_fg_fsr" } },
	{ "neither", { "r__fsr st_fsr_off", "r__framegen st_fg_off" } },
	{ "resolution", { "vid_mode 1920x1080 (60Hz)" } },
	{ "resolution back", { "vid_mode " .. c:get_string("vid_mode") } },
	{ "nothing again", {} },
	-- In one tick: the level, and this script with it, stands still under the menu.
	{ "menu", { "main_menu on", "main_menu off" }, true },
}
if qa_apply_only then
	local picked = {}
	for _, s in ipairs(steps) do
		for _, name in ipairs(qa_apply_only) do
			if s[1] == name then picked[#picked + 1] = s end
		end
	end
	steps = picked
end

local i, started, last, frames, since, longest = 0, 0, os.clock(), 0, 0, {}

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	local now = os.clock()
	local dt = (now - last) * 1000
	last = now
	if frames < 150 then return end

	if i > 0 and i <= #steps then
		since = since + 1
		if since == 5 and qa_apply_shots then c:execute("r__screenshot_every 0") end
		if now - started < 1.5 then
			longest[#longest + 1] = dt
			return
		end
		if now - started < 2.2 then return end
		table.sort(longest, function(a, b) return a > b end)
		printf(string.format("[qa] applied %s: %.1f %.1f %.1f ms, loading screen %s", steps[i][1], longest[1] or 0,
			longest[2] or 0, longest[3] or 0, tostring(device().precache_frame > 0)))
	end

	i, longest, since, started = i + 1, {}, 0, now
	local s = steps[i]
	if not s then
		if i == #steps + 1 then
			printf("DA_WATER_PROBE_DONE")
			c:execute("flush")
		end
		return
	end
	if qa_apply_shots then c:execute("r__screenshot_every 1") end
	for _, x in ipairs(s[2]) do c:execute(x) end
	if not s[3] then c:execute("vid_restart") end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

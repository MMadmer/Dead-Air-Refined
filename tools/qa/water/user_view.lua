-- The player's own view: a save loaded under the player's settings with nothing pinned (no weather, no clock,
-- the HUD as it is). Prints the renderer and its settings, the frame rate over qa_fps_ms standing still, then
-- every frame of two seconds through r__capture: a light that flips between frames shows as a jump of the
-- frames' mean brightness (tools\qa\frame_flips.py). qa_render_cmds are console commands run first.
--
--   tools\qa\dx12\Invoke-Dx12Stand.ps1 -Name view-r6 -Scenario user_view -Save <save> -ExtraArgs "-r6 -always_active"
local stage, t0, frames, fps_frames, segment = 0, 0, 0, 0, 0

local function cmd(s)
	local path = s:match("^touch:(.+)$")
	if not path then
		get_console():execute(s)
		return
	end
	local ok = pcall(function()
		local f = io.open(path, "w")
		f:write("1")
		f:close()
	end)
	printf("[qa] touch %s: %s", path, tostring(ok))
end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 120 then return end
	local now = time_global()

	if stage == 0 then
		local c = get_console()
		printf("[qa] renderer %s", tostring(c:get_string("renderer")))
		printf("[qa] mode %s aa %s fsr %s dlss %s xess %s fg %s", tostring(c:get_string("vid_mode")),
			tostring(c:get_string("r__aa")), tostring(c:get_string("r__fsr")), tostring(c:get_string("r__dlss")),
			tostring(c:get_string("r__xess")), tostring(c:get_string("r__framegen")))
		printf("[qa] rt quality %s gi %s shadows %s reflections %s", tostring(c:get_string("r__rt_quality")),
			tostring(c:get_string("r__rt_gi")), tostring(c:get_string("r__rt_shadows")),
			tostring(c:get_string("r__rt_reflections")))
		for _, s in ipairs(qa_render_cmds or {}) do cmd(s) end
		t0, stage = now, 1
	elseif stage == 1 and now - t0 > (qa_settle_ms or 8000) then
		fps_frames, t0, stage = 0, now, 2
	elseif stage == 2 then
		fps_frames = fps_frames + 1
		if now - t0 > (qa_fps_ms or 15000) then
			printf(string.format("[qa] FPS %.1f over %d frames", fps_frames * 1000 / (now - t0), fps_frames))
			cmd("r__capture 2 240")
			-- The line reaches the log file now: a tool that waits for it reads the process while it still draws.
			cmd("flush")
			t0, stage = now, 3
		end
	elseif stage == 3 and now - t0 > (qa_hold_ms or 5000) then
		segment = segment + 1
		local cmds = (qa_segments or {})[segment]
		if cmds then
			printf(string.format("[qa] segment %d: %s", segment, table.concat(cmds, "; ")))
			for _, s in ipairs(cmds) do cmd(s) end
			t0, stage = now, 5
		else
			printf("DA_WATER_PROBE_DONE")
			cmd("flush")
			stage = 4
		end
	elseif stage == 5 and now - t0 > 3000 then
		cmd("r__capture 2 240")
		t0, stage = now, 3
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

-- Copyright (c) 2026 Grizzly
-- Released under the MIT licence, see License.txt

-- The loading screen over a renderer reset (tools\qa\Run-WaterQa.ps1 -Scenario loading_reset -ExtraArgs "-r6"):
-- ray tracing switched off as the options apply it, then vid_restart twice. Each reset precaches its frames behind
-- the loading screen's own presenter, so the game's presents and the presenter's run side by side. The log carries
-- each step's marker; a run that hangs or crashes never prints the last one.
local c = get_console()
local steps = {
	{ "r__rtao 0", "r__rt_gi 0", "r__rt_shadows 0", "r__rt_reflections 0", "vid_restart" },
	{ "vid_restart" },
	{ "vid_restart" },
}
-- qa_reset_steps limits the run to its first n steps (0: the save's loading alone).
if qa_reset_steps then
	for n = #steps, qa_reset_steps + 1, -1 do steps[n] = nil end
end
local i, phase, t0, frames = 0, "next", 0, 0

local function cmd(s) c:execute(s) end

local function on_update()
	if not db.actor then return end
	frames = frames + 1
	if frames < 150 then return end
	local now = time_global()
	if phase == "next" then
		i = i + 1
		local s = steps[i]
		if not s then
			printf("DA_WATER_PROBE_DONE")
			cmd("flush")
			phase = "done"
			return
		end
		printf("[qa] loading_reset step %s", tostring(i))
		for _, x in ipairs(s) do cmd(x) end
		phase, t0 = "settle", now
	elseif phase == "settle" and now - t0 > 6000 then
		printf("[qa] loading_reset step %s survived", tostring(i))
		cmd("flush")
		phase, t0 = "next", now
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

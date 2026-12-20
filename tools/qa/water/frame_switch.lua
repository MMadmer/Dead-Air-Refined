-- What each feature of a frame costs whole, its shadows and rays included: the save's own view, one feature switched off
-- at a time against the same view with everything on (docs/dead-air/vulkan-native/PERF_DESIGN.md; the passes' own times
-- are frame_cost.lua's). Nothing of the save is pinned. "[qa] switch <n> <label>" opens the r__gpu_log lines of a mode
-- and "[qa] switched <n> <label> <ms>" closes them; "base" stands every four modes, so a drift of the card's clocks shows.
--   qa_switch_modes = "label:on command|on command:off command|off command;..."
--   qa_switch_settle, qa_switch_measure: the milliseconds a mode settles for and is measured for (3000, 4000)
--
--   tools\qa\Run-WaterQa.ps1 -Name switch -Scenario frame_switch -Save <save> -KeepShaderCache -Seconds 300 -ExtraArgs "-r6 -always_active" -Globals ...
local stage, since, frames, frames0 = "wait", 0, 0, 0
local plan, step = {}, 0

local function cmd(s) get_console():execute(s) end
local function run(list) for one in string.gmatch(list or "", "[^|]+") do cmd(one) end end
local function say(...) printf(string.format(...)) cmd("flush") end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 120 then return end
	local now = time_global()
	local past = now - since
	local function go(name) stage, since, frames0 = name, now, frames end

	if stage == "wait" then
		cmd("g_god on")
		local n = 0
		for one in string.gmatch(qa_switch_modes or "", "[^;]+") do
			if n % 4 == 0 then plan[#plan + 1] = { label = "base" } end
			local label, on, off = string.match(one, "^([^:]+):([^:]*):([^:]*)$")
			plan[#plan + 1] = { label = label, on = on, off = off }
			n = n + 1
		end
		plan[#plan + 1] = { label = "base" }
		go("settle")
	elseif stage == "settle" and past > 22000 then
		go("next")
	elseif stage == "next" then
		step = step + 1
		if not plan[step] then
			say("DA_WATER_PROBE_DONE")
			stage = "end"
			return
		end
		run(plan[step].on)
		go("switch")
	elseif stage == "switch" and past > (qa_switch_settle or 3000) then
		say("[qa] switch %d %s", step, plan[step].label)
		cmd("r__gpu_log 30")
		go("measure")
	elseif stage == "measure" and past > (qa_switch_measure or 4000) then
		say("[qa] switched %d %s %.3f", step, plan[step].label, past / (frames - frames0))
		cmd("r__gpu_log 0")
		run(plan[step].off)
		go("next")
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

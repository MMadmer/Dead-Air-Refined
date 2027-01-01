-- The breath held for an aim: the sounds are hushed while the key is down and whole again when it is let go, and the volume
-- the scripts know is not touched. The engine asks the keyboard itself, so the key is a real one: when the log says "hold K"
--
--   tools\qa\Send-HiddenDesktopKey.ps1 -DesktopName <desktop> -ProcessId <game> -VirtualKey 75 -HoldMilliseconds 3000
--   tools\qa\stand\Invoke-Stand.ps1 -Name breath -Scenario breath -Seconds 60
local stage, t0, good, bad = 0, 0, 0, 0
local lowest, told, frames = 1, nil, 0
local weapon = "wpn_ak74"
local function cmd(s) get_console():execute(s) end
local function say(...) printf("%s", "[qa-breath] " .. string.format(...)) cmd("flush") end
local function check(what, holds)
	if holds then good = good + 1 else bad = bad + 1 end
	say("%s %s", holds and "ok" or "FAILED", what)
end
local function zoom() return level.action_id("wpn_zoom") end
local function held() return level.get_sound_state("breath") > 0 end

local function on_update()
	if not db.actor or stage == 6 then return end
	device():pause(false)
	local now = time_global()
	local function after(ms) return now - t0 > ms end
	local function go(to) t0 = now stage = to end
	if stage >= 3 then
		level.hold_action(zoom())
		lowest = math.min(lowest, level.get_snd_volume())
	end

	if stage == 0 then
		cmd("g_god on")
		cmd("bind sprint_toggle kK")
		alife():create(weapon, db.actor:position(), db.actor:level_vertex_id(), db.actor:game_vertex_id(), db.actor:id())
		go(1)
	elseif stage == 1 and after(2000) then
		db.actor:move_to_slot(db.actor:object(weapon), 3)
		db.actor:activate_slot(3)
		go(2)
	elseif stage == 2 and after(6000) then
		check("the mix has a state for the breath", level.has_sound_state("breath"))
		check("nothing is hushed before", not held() and level.get_snd_volume() == 1)
		level.press_action(zoom())
		say("hold K")
		go(3)
	elseif stage == 3 and held() then
		told = level.get_snd_volume()
		go(4)
	elseif stage == 3 and after(20000) then
		check("the breath is heard to be held", false)
		go(5)
	elseif stage == 4 then
		frames = frames + 1
		if not held() then
			check("it is held for as long as the key, " .. frames .. " frames in " .. (now - t0) .. " ms", now - t0 > 2000)
			go(5)
		end
	elseif stage == 5 and after(1000) then
		check("nothing is left of it after", not held())
		check("the volume of the scripts was never touched: " .. lowest, lowest == 1 and told == 1)
		level.release_action(zoom())
		cmd("bind sprint_toggle kLSHIFT")
		say("%d ok, %d failed", good, bad)
		printf("DA_WATER_PROBE_DONE")
		cmd("flush")
		stage = 6
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

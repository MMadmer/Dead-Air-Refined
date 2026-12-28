-- The life of the world in the game (docs/dead-air/LIFE.md, 17): the world is written out as `life_table` reads it, the
-- life runs in the game's own time, its invariants are held, and days are let pass on top of that when asked for.
--
--   tools\qa\ai\Invoke-AiRun.ps1 -Name life-new -Scenario life -NewGame -Globals 'qa_life_seconds = 60'
--   tools\qa\ai\Invoke-AiRun.ps1 -Name life-day8 -Scenario life -Save qa_day8 -Globals 'qa_life_days = 5' `
--       -ExtraArgs '-force_flushlog -always_active -dbg'
--
-- qa_life_seconds: how long it is watched (60). qa_life_days: how many days pass after that (0); with -dbg alone.
-- qa_life_save: the name of a save made two seconds after they have passed, while most of what they brought still waits.
-- qa_life_after: the name of a save made at the end.
-- qa_life_mode: the name of a game mode that is on for ten seconds after the first check, the way an old save learns it.
-- qa_life_profile: what the thread of the game does in the first twenty seconds after them (dar_profile_stop).
-- With a new game the script runs twice: on fake_start, where it waits, and on the level the player starts at.
local function cmd(s) get_console():execute(s) end

local watched, days = qa_life_seconds or 60, qa_life_days or 0
local t0, quit_at
local step, next_at = 0, 0

local function say(fmt, ...)
	printf("%s", string.format("[qa-life] t=%.1f ", t0 and (time_global() - t0) / 1000 or 0) .. string.format(fmt, ...))
end

local steps = {
	function()
		cmd("life_facts qa_life")
		cmd("life_stories")
		cmd("life_faction")
		cmd("life_check")
		return watched
	end,
	function()
		if not qa_life_mode then return 0 end
		cmd("xms_modes " .. qa_life_mode)
		return 10
	end,
	function()
		if not qa_life_mode then return 0 end
		cmd("life_stories")
		cmd("life_check")
		cmd("xms_modes none")
		return 10
	end,
	function()
		if qa_life_mode then cmd("life_stories") end
		cmd("life_facts off")
		cmd("life_decisions")
		cmd("life_check")
		cmd("life_faction")
		if days == 0 then return 0 end
		cmd("g_god 1") -- nobody eats and drinks for the player meanwhile
		if qa_life_profile then cmd("dar_profile_start 1000") end
		cmd("life_days " .. days)
		return 2
	end,
	function()
		if days == 0 then return 0 end
		if qa_life_save then cmd("save " .. qa_life_save) end
		return 18
	end,
	function()
		if days > 0 then
			if qa_life_profile then cmd("dar_profile_stop 45") end
			cmd("life_decisions")
			cmd("life_check")
			cmd("life_faction")
			return 25
		end
		return 0
	end,
	function()
		if days > 0 then
			cmd("life_decisions")
			cmd("life_check")
		end
		if not qa_life_after then return 0 end
		cmd("save " .. qa_life_after)
		return 5 -- the files are written beside the game, and the mark below ends it
	end,
	function()
		say("level=%s done", level.name())
		printf("%s", "DA_WATER_PROBE_DONE")
		cmd("flush")
		quit_at = time_global() + 2000
		return 1e9
	end,
}

local function on_first_update()
	cmd("g_pause_in_background 0")
	cmd("main_menu off")
	device():pause(false)
	if level.name() == "fake_start" then return end
	t0 = time_global()
	next_at = t0 + 5000
	say("level=%s", level.name())
end

local function on_update()
	device():pause(false)
	if quit_at then
		if time_global() >= quit_at then
			quit_at = nil
			cmd("quit")
		end
	elseif t0 and time_global() >= next_at then
		step = step + 1
		next_at = time_global() + steps[step]() * 1000
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_first_update", on_first_update)
	RegisterScriptCallback("actor_on_update", on_update)
end

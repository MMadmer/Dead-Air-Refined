-- What 1.7.0 fixed after the players' reports, by the numbers alone: a list nothing is chosen in answers -1, two guns
-- that claim one slot leave one of them in the ruck, a double-barrel sways as its owner walks (qa_hands_state names
-- another motion walking than standing), and a foot in the season's snow treads on the snow (qa_snow_probe; the steps
-- themselves are heard, not printed).
--
--   tools\qa\Run-WaterQa.ps1 -Name fixes -Scenario fixes_170 -Save qa_meadow -KeepShaderCache -Seconds 60
local passed, total, frames, current, t0 = 0, 0, 0, 1, 0
local walking, season = false, nil
local gun = "wpn_bm16"

local function cmd(s) get_console():execute(s) end
local function say(s) printf(s) cmd("flush") end
local function check(what, ok, detail)
	total = total + 1
	if (ok) then passed = passed + 1 end
	say(string.format("[qa] %s %s %s", what, ok and "PASS" or "FAIL", tostring(detail or "")))
end
local function give(section)
	local a = db.actor
	alife():create(section, a:position(), a:level_vertex_id(), a:game_vertex_id(), a:id())
end

local steps = {
	{ 0, function()
		season = get_console():get_string("r__season")
		cmd("g_god on")
		cmd("r__season january")
		local list = CUIListBox()
		check("list-index", list:GetSelectedIndex() == -1, list:GetSelectedIndex())
		give(gun)
		give("wpn_toz34")
	end },
	{ 1500, function()
		db.actor:move_to_slot(db.actor:object(gun), 3)
		db.actor:move_to_slot(db.actor:object("wpn_toz34"), 3)
		db.actor:move_to_slot(db.actor:object(gun), 3)
	end },
	{ 500, function()
		local held = db.actor:item_in_slot(3)
		check("one-gun-a-slot", held and held:section() == gun, held and held:section())
		db.actor:activate_slot(3)
	end },
	{ 3000, function()
		cmd("qa_snow_probe")
		say("[qa] standing")
		cmd("qa_hands_state")
		walking = true
		level.press_action(level.action_id("forward"))
	end },
	{ 2500, function()
		say("[qa] walking")
		cmd("qa_hands_state")
		cmd("qa_snow_probe")
		walking = false
	end },
	{ 500, function()
		cmd("r__season " .. season)
		say(string.format("[qa] fixes DONE %d/%d", passed, total))
		say("DA_WATER_PROBE_DONE")
	end },
}

local function on_update()
	if not db.actor then return end
	frames = frames + 1
	if frames < 90 or not steps[current] then return end
	device():pause(false)
	if walking then level.hold_action(level.action_id("forward")) end
	local now = time_global()
	if (current == 1 or now - t0 > steps[current][1]) then
		t0 = now
		current = current + 1
		steps[current - 1][2]()
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

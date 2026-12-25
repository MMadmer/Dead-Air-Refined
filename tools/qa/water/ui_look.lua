-- The game's windows as a player sees them, one picture each: the HUD with a gun in the hands, the inventory, every page
-- of the PDA, a talk with the nearest man, the trade with him.
-- "[qa] SHOT nn <window>" names them.
--
--   tools\qa\Run-WaterQa.ps1 -Name ui -Scenario ui_look -Save qa_pedro -Seconds 120
local frames, at, t0, shots = 0, 0, nil, 0
local man
local steps = {}

local function cmd(s) get_console():execute(s) end
local function say(s) printf("%s", s) cmd("flush") end
local function step(wait, act, name) steps[#steps + 1] = { wait = wait, act = act, name = name } end
local function pda() return ActorMenu.get_pda_menu() end

step(500, function()
	for _, slot in ipairs({ 3, 2, 1 }) do
		if db.actor:item_in_slot(slot) then db.actor:activate_slot(slot) break end
	end
end)
step(3500, nil, "hud")
step(100, function() get_hud():ShowActorMenu() end)
step(2500, nil, "inventory")
step(100, function()
	get_hud():HideActorMenu()
	pda():ShowDialog(true)
end)
for _, page in ipairs({ "eptTasks", "eptMap", "eptContacts", "eptRanking", "eptStatistics", "eptLogs", "eptEncyclopedia" }) do
	step(100, function() pda():SetActiveSubdialog(page) end)
	step(1500, nil, "pda " .. page)
end
step(100, function() pda():HideDialog() end)
step(500, function()
	local near = 1e9
	for _, id in pairs(db.OnlineStalkers or {}) do
		local st = db.storage[id]
		local npc = st and st.object
		if npc and npc:alive() and npc:relation(db.actor) ~= game_object.enemy then
			local d = npc:position():distance_to_sqr(db.actor:position())
			if d < near then near, man = d, npc end
		end
	end
	if man then
		say("[qa] talks with " .. man:name())
		db.actor:run_talk_dialog(man, false)
	end
end)
step(2000, nil, "talk")
step(100, function() if man then db.actor:start_trade(man) end end)
step(2000, nil, "trade")
step(100, function()
	if db.actor:is_talking() then db.actor:stop_talk() end
	get_hud():HideActorMenu()
end)
step(500, function() end)

local on_update
function on_update()
	if not db.actor then return end
	frames = frames + 1
	if frames < 120 then return end
	local now = time_global()
	t0 = t0 or now
	local s = steps[at + 1]
	if s and now - t0 < s.wait then return end
	t0, at = now, at + 1
	if not s then return end
	if s.act then
		s.act()
		if at < #steps then return end
		say("[qa] ui DONE")
		say("DA_WATER_PROBE_DONE")
		return
	end
	shots = shots + 1
	say(string.format("[qa] SHOT %02d %s", shots, s.name))
	-- The whole picture, the windows with it (r__screenshot_every takes the scene without them).
	cmd("screenshot ui_look_" .. shots)
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

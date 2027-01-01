-- The skinning of a mutant: a beast is laid dead before the player, who has a knife in his hand. The log says for each step what
-- was asked and what came of it ("ok" or "FAILED"), and ends with the count of both.
--
--   qa_sk_beast = "boar_01a_weak"   who lies there
--   qa_sk_key = true            the step that ends the first scene is a real key: Send-HiddenDesktopKey.ps1 presses W when the
--                               log says "press W"; without it the script asks the scene the way the engine does
--
-- A carcass is opened with the scene, a press of a key ends it before the window comes, the second time it is played to its end;
-- from then on the window comes at once. Cutting a part plays the scene again: cut short it leaves the part on the carcass and
-- the knife whole, played to its end it gives the part and wears the knife.
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name skin -Scenario skinning -Seconds 110 -WindowShots
local stage, t0, frames, id, good, bad, before, shown = 1, 0, 0, nil, 0, 0, {}, nil
local function cmd(s) get_console():execute(s) end
local function say(...) printf("%s", "[qa-skin] " .. string.format(...)) cmd("flush") end
local function check(what, holds)
	if holds then good = good + 1 else bad = bad + 1 end
	say("%s %s", holds and "ok" or "FAILED", what)
end

local function carcass() return id and level.object_by_id(id) end
local function playing() return enhanced_animations.used_monster ~= nil end
local function knife() return db.actor:item_in_slot(1) end
local function window() return level.main_input_receiver() and shown or nil end
-- The window of the parts tells of itself: what the engine returns is the dialog without what its script keeps.
local function catch_the_window()
	for i = 1, 20 do
		local name, class = debug.getupvalue(ui_mutant_loot.open_by_id, i)
		if name == "window" then
			local fill = class.FillList
			class.FillList = function(self) shown = self fill(self) end
			return
		end
	end
	check("the window of the parts is known", false)
end
-- What a carcass gives is rolled from its own number: this one is rolled without it until it has something.
local function sure_of_loot()
	local roll = itms_manager.loot_mutant
	itms_manager.loot_mutant = function(obj, clsid, loot, ...)
		local seed = math.randomseed
		math.randomseed = function() end
		for i = 1, 100 do
			if not next(loot) then roll(obj, clsid, loot, ...) end
		end
		math.randomseed = seed
	end
end
local function use() itms_manager.monster_on_actor_use_callback(carcass(), db.actor) end
local function parts() local n = 0 for _, t in pairs(utils.se_obj_load_var(id, carcass():name(), "se_loot") or {}) do n = n + t.count end return n end
local function things() local n = 0 db.actor:iterate_inventory(function() n = n + 1 end, db.actor) return n end
local function note() before = { parts = parts(), things = things(), worn = knife():condition() } end
-- A press as the level takes it: refused while the input is kept, after the scene has been asked.
local function press(name)
	local action, kept = key_bindings[name], game.only_movekeys_allowed()
	if kept and not (da_before_refused_press(action) and not game.only_movekeys_allowed()) then return end
	level.press_action(action)
	level.release_action(action)
end
local function cut_one() window():CutOne() end

-- { seconds to wait, what is done }
local steps = {
	{ 3, function()
		cmd("g_god off") cmd("ui_lessons 0")
		catch_the_window()
		sure_of_loot()
		if not knife() then alife():create("wpn_knife5", db.actor:position(), db.actor:level_vertex_id(), db.actor:game_vertex_id(), 0) end
		local at = vector():set(db.actor:position()):add(vector():set(db.actor:direction()):mul(1.6))
		id = alife():create(qa_sk_beast or "boar_01a_weak", at, db.actor:level_vertex_id(), db.actor:game_vertex_id()).id
	end },
	{ 2, function()
		if not knife() then db.actor:move_to_slot(db.actor:object("wpn_knife5"), 1) end
		carcass():kill(db.actor)
		db.actor:activate_slot(1)
	end },
	{ 3, function()
		check("the knife is in the hand", db.actor:active_slot() == 1)
		check("the carcass is closed", not ui_mutant_loot.is_opened(carcass()))
		use()
		check("the opening is a scene", playing())
	end },
	-- A real key takes up to two seconds from the line of the log to the game: it is asked for early in the scene.
	{ qa_sk_key and 0.2 or 1.8, function()
		cmd("screenshot skin_open")
		press("kUSE")
		check("the use key does not end it", playing())
		if qa_sk_key then say("press W") else press("kFWD") end
	end },
	{ qa_sk_key and 2.45 or 1, function()
		check("a step ends it", not playing())
		check("no window came", not window())
		check("the carcass is closed still", not ui_mutant_loot.is_opened(carcass()))
	end },
	{ 1, function()
		check("the knife is back", db.actor:active_slot() == 1)
		use()
	end },
	{ 1.8, function()
		press("kQUIT")
		check("Escape ends it", not playing())
	end },
	{ 1, function()
		check("and opens no menu", not window() and not device():is_paused())
		use()
	end },
	{ 5, function()
		check("played to its end it opens the window", not playing() and window() ~= nil)
		check("the carcass is opened", ui_mutant_loot.is_opened(carcass()))
		cmd("screenshot skin_window")
		window():HideDialog()
	end },
	{ 1, function()
		use()
		check("the window comes at once", not playing() and window() ~= nil)
		note()
		cut_one()
		check("the cut is a scene", playing() and not window())
	end },
	{ 1.8, function()
		cmd("screenshot skin_cut")
		press("kWPN_2")
		check("another weapon ends it", not playing())
	end },
	{ 2.5, function()
		check("the other weapon is in the hand", db.actor:active_slot() == 2 or not db.actor:item_in_slot(2))
		check("the part is on the carcass", parts() == before.parts and things() == before.things)
		check("the knife is whole", math.abs(knife():condition() - before.worn) < 0.0001)
		db.actor:activate_slot(1)
	end },
	{ 2, function() use() note() cut_one() end },
	{ 5, function()
		check("the part is the player's", parts() == before.parts - 1 and things() == before.things + 1)
		check("the knife is worn", knife():condition() < before.worn)
		check("the player has his hands", db.actor:active_slot() == 1 and not game.only_movekeys_allowed())
		use() note()
		local w = window()
		if w then w:OnButton_ok_all() end
	end },
	{ 5, function()
		check("all the rest is cut out at once", things() == before.things + before.parts)
		check("the carcass is empty", utils.se_obj_load_var(id, carcass():name(), "looted") == "true")
		say("%d ok, %d failed", good, bad)
		say("DA_WATER_PROBE_DONE")
	end },
}

local function on_update()
	if not db.actor then return end
	frames = frames + 1
	if frames < 60 then return end
	local now = time_global()
	if t0 == 0 then t0 = now end
	local step = steps[stage]
	if not step or now - t0 < step[1] * 1000 then return end
	stage, t0 = stage + 1, now
	local done, why = pcall(step[2])
	if not done then check("step " .. (stage - 1) .. ": " .. tostring(why), false) end
end
function on_game_start() RegisterScriptCallback("actor_on_update", on_update) end

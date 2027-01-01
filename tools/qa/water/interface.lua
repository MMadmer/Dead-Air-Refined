-- The windows of the game one after another, each a shot of the window and an audit of what it shows: words that do not
-- fit, nodes off the screen, controls over one another.
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name interface -Scenario interface -Save <any> -WindowShots -Seconds 240
--       -Globals 'qa_part = "items"'         (hud, scratch, effects, items, cards, story, talk, workshop, pda, services, first, menu, options, colors, walk, monkey;
--       several by a space; all without it but menu, walk and monkey)
--
-- qa_pad = "xbox" plays the same with a gamepad in the hands: the frame of the choice, the hints of its buttons.
-- qa_theme = "rust" takes another palette.
-- qa_compare = true draws every window anew now and then and names the one that changed without a word.
local frames, shots = 0, 0
local dlg, pause

local function cmd(s) get_console():execute(s) end

local steps = {}
local function step(wait, fn) steps[#steps + 1] = { wait, fn } end
-- From a step: what goes right after it.
local current = 1
local function insert(more)
	for i, one in ipairs(more) do table.insert(steps, current + i - 1, one) end
end
local function part(name) return not qa_part or (" " .. qa_part .. " "):find(" " .. name .. " ", 1, true) end

-- The window is grabbed a moment after the line: nothing changes until it is surely taken.
local function shot(name, wait)
	step(wait or 700, function()
		shots = shots + 1
		printf(string.format("[qa] SHOT %02d_%s", shots, name))
		cmd("dar_ui_audit -")
		cmd("flush")
	end)
	step(1300, function() end)
end

local function hide()
	step(0, function()
		if dlg then dlg:HideDialog() end
		dlg = nil
		get_hud():HideActorMenu()
		get_hud():HidePdaMenu()
	end)
	step(500, function() end)
end

-- A dialog of a script, shown the way its owner shows it.
local function dialog(name, make, after)
	step(0, function()
		local ok, trouble = pcall(function()
			dlg = make()
			dlg.owner = dlg.owner or { ShowDialog = function() end, Show = function() end }
			dlg:ShowDialog(true)
			if after then after(dlg) end
		end)
		if not ok then printf("[qa] %s FAIL %s", name, tostring(trouble)) end
	end)
	shot(name)
end

local function window(name)
	step(0, function() cmd("dar_ui_open " .. name) end)
	shot(name, 1500)
end

local function give(...)
	for _, section in ipairs({ ... }) do
		if system_ini():section_exist(section) then
			alife():create(section, db.actor:position(), db.actor:level_vertex_id(), db.actor:game_vertex_id(), db.actor:id())
		end
	end
end

step(0, function()
	cmd("g_god on")
	level.set_time_factor(0.0001)
	if qa_theme then
		cmd("ui_theme " .. qa_theme)
		get_console():execute_deferred("ui_restart")
	end
	if qa_pad then cmd("dar_pad connect " .. qa_pad) end
	if qa_compare then
		cmd("dar_ui_compare 1")
		printf("[qa] cached pictures are compared with fresh ones: %s", get_console():get_string("dar_ui_compare"))
	end
end)
if qa_pad then
	step(500, function() cmd("dar_pad b 1") end)
	step(100, function() cmd("dar_pad b 0") end)
end

if part("hud") then
	shot("hud", 1500)
	step(0, function()
		news_manager.send_tip(db.actor, game.translate_string("st_itm_stash"), nil, "default")
		cmd("g_god off")
		-- A hit the player deals himself has no side to show.
		local foe
		for id, state in pairs(db.storage) do
			if id ~= 0 and state.object and IsStalker(state.object) then foe = state.object end
		end
		for _, from in ipairs({ { 1, 0 }, { -0.6, 0.8 } }) do
			local h = hit()
			h.power, h.impulse, h.type, h.draftsman = 0.12, 1, hit.wound, foe or db.actor
			h.direction = vector():set(from[1], 0, from[2])
			h:bone("bip01_spine")
			db.actor:hit(h)
		end
		printf("[qa] hit by %s", foe and foe:name() or "himself: no arcs")
	end)
	shot("hud_hit", 150)
	-- The tasks are shown while the key is held: a pad alone can hold it here.
	if qa_pad then
		step(0, function() cmd("dar_pad misc1 1") end)
		shot("hud_tasks", 400)
		step(0, function() cmd("dar_pad misc1 0") end)
	end
	step(0, function() cmd("g_god on") end)
	step(1500, function() cmd("dar_ui_stats") end)
	step(5000, function() printf("[qa] a still HUD, five seconds:") cmd("dar_ui_stats") end)
end

-- An anomaly the outfit stops, and one it all but stops: the bar of health shows itself however little was taken, and for a blow
-- that took nothing as well. The blows grow until one gets through.
if part("scratch") then
	local was, taken
	local function shock(power)
		was = db.actor.health
		local h = hit()
		h.power, h.impulse, h.type, h.draftsman = power, 0, hit.shock, db.actor
		h.direction = vector():set(1, 0, 0)
		h:bone("bip01_spine")
		db.actor:hit(h)
	end
	step(0, function() cmd("g_god off") end)
	shot("scratch_before", 6000)
	step(0, function() shock(0.2) end)
	shot("scratch_stopped", 700)
	step(0, function() printf("[qa] a blow of 0.2 took " .. string.format("%.6f", was - db.actor.health)) end)
	step(9000, function() end)
	for i = 0, 60 do
		local power = 0.2 * 1.05 ^ i
		step(0, function()
			if not taken then shock(power) end
		end)
		step(60, function()
			if not taken and db.actor.health < was then
				taken = true
				printf("[qa] a blow of " .. power .. " took " .. string.format("%.6f", was - db.actor.health))
				printf("[qa] SHOT 03_scratch_taken")
				cmd("flush")
			end
		end)
	end
	step(1300, function() end)
	step(0, function() cmd("g_god on") end)
end

-- Medicines that work: their signs on the HUD in the rings of their time, and the list beside the inventory.
local function medicines()
	local taken = { "drug_booster", "drug_radioprotector", "drug_psy_blockade", "drug_antidot", "medkit_army", "antirad" }
	step(0, function() give(unpack(taken)) end)
	step(2500, function()
		for _, section in ipairs(taken) do
			local object = db.actor:object(section)
			if object then db.actor:eat(object) end
		end
	end)
end

if part("effects") then
	medicines()
	-- A message has its writer and the hour; a round sign of a script stands among the medicines.
	step(0, function()
		local said = game.translate_string("st_itm_stash")
		db.actor:give_game_news(db.actor:character_name(), said, "ui_iconsTotal_grouping", 0, 9000, 0)
		db.actor:give_game_news(db.actor:character_name(), said .. ". " .. said .. ". " .. said .. ". " .. said, "ui_iconsTotal_grouping", 0, 9000, 0)
		get_hud():AddCustomStatic("can_use_weapon_now", true):wnd():InitTexture("ui_inGame2_circle_hunger_yellow")
	end)
	shot("effects_new", 500)
	shot("effects", 7000)
	-- What lies in one cell in number: the grenades of the slot, no more bolts than their section allows.
	step(0, function()
		cmd("g_infinite_bolts 0")
		for _ = 1, 4 do give("grenade_f1", "grenade_rgd5") end
		for _ = 1, 60 do give("bolt") end
	end)
	step(2500, function() end)
	window("inventory")
	hide()
end

if part("items") then
	window("inventory")
	step(0, function() cmd("dar_ui_stats") end)
	step(3000, function() printf("[qa] a still inventory, three seconds:") cmd("dar_ui_stats") end)
	hide()
	window("trade")
	hide()
	window("upgrade")
	hide()
	window("loot")
	hide()
	window("stash")
	hide()
	-- A carcass of its own: whom the player finds here is alive.
	local beast
	step(0, function()
		beast = alife():create("dog_weak_brown", db.actor:position(), db.actor:level_vertex_id(), db.actor:game_vertex_id())
	end)
	step(1500, function()
		local object = level.object_by_id(beast.id)
		if not object then return end
		object:kill(db.actor)
		utils.save_var(object, "loot", { meat_dog = { count = 2 }, mutant_part_dog_tail = { count = 1 } })
	end)
	step(3000, function() end)
	window("mutant")
	step(0, function() cmd("dar_ui_key kESCAPE") end)
	hide()
end

if part("talk") then
	-- Who has just been come to may not be ready to talk yet: he is asked once more.
	step(0, function() cmd("dar_ui_open talk") end)
	step(3000, function() if not db.actor:is_talking() then cmd("dar_ui_open talk") end end)
	shot("talk", 1500)
	if qa_pad then
		-- The history is moved by the stick that scrolls.
		for _ = 1, 4 do
			step(0, function() cmd("dar_pad a 1") end)
			step(100, function() cmd("dar_pad a 0") end)
			step(900, function() end)
		end
		shot("talk_said", 500)
		step(0, function() cmd("dar_pad righty -1") end)
		step(500, function() cmd("dar_pad righty 0") end)
		shot("talk_scrolled", 300)
	end
	step(0, function() cmd("dar_ui_key kESCAPE") end)
	hide()
end

-- The cards of what is worn, each on its own thing, and the same things on the bench of a technician.
if part("cards") then
	local worn = {}
	step(0, function()
		for _, slot in ipairs({ 2, 7, 12 }) do
			local item = db.actor:item_in_slot(slot)
			if item then
				item:set_condition(0.637)
				worn[#worn + 1] = item:section()
			end
		end
		cmd("dar_ui_open inventory")
	end)
	local function over(index, name)
		step(1200, function() if worn[index] then cmd("dar_ui_cursor_item " .. worn[index]) end end)
		shot(name, 1500)
	end
	over(1, "card_weapon")
	over(2, "card_suit")
	over(3, "card_helmet")
	step(1000, function()
		local plain
		db.actor:iterate_inventory(function(_, item)
			if item:section():find("addon", 1, true) then plain = item:section() end
		end, nil)
		cmd("dar_ui_cursor_item " .. (plain or "device_torch"))
	end)
	shot("card_plain", 1500)
	hide()
	step(0, function() cmd("dar_ui_open upgrade") end)
	for index, name in ipairs({ "bench_weapon", "bench_suit" }) do
		step(1500, function()
			if worn[index] then cmd("dar_ui_cursor_item " .. worn[index]) end
			cmd("dar_ui_click left")
		end)
		shot(name, 1500)
	end
	hide()
end

-- What is told of a weapon stays on its card whatever key is pressed over it. The keys the window asks the keyboard about are
-- real ones: at "[qa] press <key>" send it by tools\qa\Send-HiddenDesktopKey.ps1.
if part("story") then
	local weapon
	step(0, function()
		local item = db.actor:item_in_slot(2) or db.actor:item_in_slot(3)
		weapon = item and item:section()
		cmd("dar_ui_open inventory")
	end)
	local function over(name)
		step(400, function() if weapon then cmd("dar_ui_cursor_item " .. weapon) end end)
		shot(name, 1600)
	end
	over("story_first")
	for _, key in ipairs({ "alt", "ctrl" }) do
		step(300, function() printf("[qa] press %s", key) cmd("flush") end)
		shot("story_at_" .. key, 3500)
		step(300, function() cmd("dar_ui_cursor 10 10") end)
		over("story_after_" .. key)
		step(300, function() cmd("dar_ui_hold " .. key) end)
		shot("story_held_" .. key, 1200)
		step(300, function() cmd("dar_ui_hold none") end)
		shot("story_let_go_" .. key, 1200)
	end
	hide()
end

if part("workshop") then
	step(0, function()
		give("itm_repairkit_tier_1", "itm_repairkit_tier_3", "itm_drugkit", "sewing_kit_b", "repairkit_p", "lead_box",
			"af_medusa", "af_night_star", "meat_dog", "kolbasa", "matches", "rope", "duct_tape", "glue_a", "wpn_pm", "wpn_ak74")
	end)
	step(3000, function() end)
	local function kit(name, script, class, section, fill)
		dialog(name, function()
			local item = section and db.actor:object(section)
			local make = _G[script][class]
			if class == "craft_ui" or class == "cooking_ui" then return make(get_hud(), section) end
			if class == "arty_ui" then return make(get_hud(), item) end
			if class == "backpack_ui" then return make(get_hud(), 0, "treasure") end
			return make(get_hud(), item, section)
		end, function(made) if fill then made[fill](made) end end)
		hide()
	end
	kit("craft", "ui_itm_craft", "craft_ui", "itm_repairkit_tier_3", "FillCraftList")
	kit("drugs", "ui_itm_craft", "craft_ui", "itm_drugkit", "FillCraftList")
	kit("repair", "ui_itm_repair", "repair_ui", "repairkit_p", "FillList")
	kit("cooking", "ui_itm_cooking", "cooking_ui", "wood_stove", "FillList")
	kit("container", "ui_itm_container", "arty_ui", "lead_box", "FillPartsList")
	kit("stash_name", "ui_itm_backpack", "backpack_ui")
end

-- Hands of no sense: windows opened over one another, buttons and clicks at random, some twenty of them a second. Nothing
-- but a fault is to be found, best under AddressSanitizer. qa_seed tells one such minute from another, qa_minutes is how long.
if qa_part == "monkey" then
	local seed = qa_seed or 1
	local function any(n)
		seed = (seed * 48271) % 2147483647
		return seed % n + 1
	end
	local WINDOWS = { "inventory", "trade", "upgrade", "loot", "stash", "talk" }
	local PAGES = { "eptTasks", "eptRanking", "eptRelations", "eptContacts", "eptEncyclopedia", "eptLogs" }
	local BUTTONS = { "dpup", "dpdown", "dpleft", "dpright", "dpup", "dpdown", "dpleft", "dpright", "a", "x", "y", "b",
		"leftshoulder", "rightshoulder" }
	local STICKS = { "leftx", "lefty", "rightx", "righty" }
	local till, opened, held

	local function act()
		local now, what = time_global_async(), any(100)
		till = till or now + 60000 * (qa_minutes or 1)
		if held then
			cmd("dar_pad " .. held .. " 0")
			held = nil
		elseif what <= 12 then
			get_hud():HidePdaMenu()
			cmd("dar_ui_open " .. WINDOWS[any(#WINDOWS)])
			opened = (opened or 0) + 1
		elseif what <= 16 then
			get_hud():HideActorMenu()
			ActorMenu.get_pda_menu():ShowDialog(true)
			ActorMenu.get_pda_menu():SetActiveSubdialog(PAGES[any(#PAGES)])
			opened = (opened or 0) + 1
		elseif what <= 20 then
			get_hud():HideActorMenu()
			get_hud():HidePdaMenu()
		elseif what <= 40 then
			cmd(string.format("dar_ui_click %s %d %d", any(4) == 1 and "right" or "left", any(1024) - 1, any(768) - 1))
		elseif what <= 55 then
			cmd(string.format("dar_ui_cursor %d %d", any(1024) - 1, any(768) - 1))
		elseif qa_pad and what <= 62 then
			held = STICKS[any(#STICKS)]
			cmd(string.format("dar_pad %s %d", held, any(2) * 2 - 3))
		elseif qa_pad then
			held = BUTTONS[any(#BUTTONS)]
			cmd("dar_pad " .. held .. " 1")
		end
		if now < till then
			step(20 + any(60), act)
		else
			printf(string.format("[qa] monkey: %d windows opened, seed %d", opened or 0, qa_seed or 1))
		end
	end
	step(500, act)
end

if part("pda") then
	step(0, function()
		get_hud():HideActorMenu()
		ActorMenu.get_pda_menu():ShowDialog(true)
	end)
	shot("pda", 3000)
	for _, page in ipairs({ "eptTasks", "eptRanking", "eptRelations", "eptContacts", "eptEncyclopedia", "eptLogs" }) do
		step(0, function() ActorMenu.get_pda_menu():SetActiveSubdialog(page) end)
		shot("pda_" .. page)
	end
	step(0, function() cmd("dar_ui_stats") end)
	step(3000, function() printf("[qa] a still PDA, three seconds:") cmd("dar_ui_stats") end)
	hide()
end

if part("services") then
	dialog("sleep", function() return ui_sleep_dialog.sleep_dialog() end, function(d) d:Initialize() end)
	hide()
	dialog("numpad", function() return ui_numpad.numpad() end)
	hide()
	dialog("save", function() return ui_save_dialog.save_dialog() end, function(d) d:FillList() end)
	hide()
	dialog("load", function() return ui_load_dialog.load_dialog() end, function(d) d:FillList() end)
	hide()
	dialog("debug", function() return ui_debug_main.debug_ui(get_hud()) end, function(d) d:Reinit(true) end)
	hide()
	dialog("new_game", function() return ui_mm_faction_select.faction_ui() end)
	hide()
	dialog("weather", function() return atmosfear_options.af_options_dialog() end)
	hide()
	for _, kind in ipairs({ "update", "update downloading", "update_major", "bug_report", "content", "content repairing",
		"crash_prompt" }) do
		step(0, function() cmd("dar_ui_dialog " .. kind) end)
		shot((kind:gsub(" ", "_")))
		step(0, function() cmd("dar_ui_key kESCAPE") end)
		step(500, function() end)
	end
end

-- What is asked before the first game: the colours by the gamepad (qa_pad), or by the mouse.
if part("first") then
	local function pad(button, wait)
		step(wait or 250, function() cmd("dar_pad " .. button .. " 1") end)
		step(80, function() cmd("dar_pad " .. button .. " 0") end)
	end
	local function colors(name)
		step(300, function()
			local now = {}
			for _, of in ipairs({ "r__color_base_r", "r__color_base_g", "r__color_base_b", "r2_vibrance_val", "rs_c_gamma" }) do
				now[#now + 1] = get_console():get_string(of)
			end
			printf("[qa] colours %s: %s", name, table.concat(now, " "))
		end)
	end
	step(0, function() cmd("dar_ui_dialog first_choices") end)
	colors("own")
	shot("first_own")
	if qa_pad then
		pad("dpdown", 0)
		pad("dpdown")
		pad("dpright")
		colors("next")
		shot("first_next")
		pad("dpright", 0)
		colors("one more")
		pad("a", 0)
		shot("first_list")
		pad("b", 0)
	else
		-- The last rows of the list lie under the lower edge of the window.
		local field, last, before_last = "640 439", { 640, 623 }, { 640, 593 }
		step(500, function() cmd("dar_ui_click left " .. field) end)
		step(300, function() cmd("dar_ui_cursor " .. table.concat(last, " ")) end)
		shot("first_list")
		step(0, function() cmd("dar_ui_click left " .. table.concat(last, " ")) end)
		colors("the last")
		step(300, function() cmd("dar_ui_click left " .. field) end)
		step(300, function() cmd("dar_ui_click left " .. table.concat(before_last, " ")) end)
		colors("the one before it")
		shot("first_chosen")
	end
	step(500, function() cmd("dar_ui_key kESCAPE") end)
	step(500, function() end)
end

if part("services") or part("colors") then
	step(0, function() cmd("dar_ui_colors") end)
	shot("colors")
	-- The gamepad goes down to the wheel, takes its mark and leads it to the side and up.
	if qa_pad then
		for _, button in ipairs({ "dpdown", "dpdown", "dpdown", "dpdown", "dpdown", "a", "dpright", "dpright", "dpright", "dpright",
			"dpright", "dpright", "dpup", "dpup", "dpup", "dpup" }) do
			step(60, function() cmd("dar_pad " .. button .. " 1") end)
			step(40, function() cmd("dar_pad " .. button .. " 0") end)
		end
		step(60, function() cmd("dar_ui_cursor") end)
		shot("colors_wheel")
		step(60, function() cmd("dar_pad a 1") end)
		step(40, function() cmd("dar_pad a 0") end)
		step(60, function() cmd("dar_pad dpdown 1") end)
		step(40, function() cmd("dar_pad dpdown 0") end)
		step(60, function() cmd("dar_ui_cursor") end)
	end
	step(0, function() cmd("dar_ui_key kESCAPE") end)
end

-- The pause over the game with its windows, then the main menu with the same ones.
if qa_part == "menu" then
	local function windows(of, names)
		for _, name in ipairs(names) do
			step(0, function()
				local ok, trouble = pcall(function() pause["OnButton_" .. name](pause) end)
				if not ok then printf("[qa] %s FAIL %s", name, tostring(trouble)) end
			end)
			shot(of .. name:gsub("_clicked", ""), 2500)
			step(0, function() cmd("dar_ui_key kESCAPE") end)
			step(1200, function() end)
		end
	end
	step(0, function() cmd("main_menu on") end)
	shot("pause", 2000)
	windows("pause_", { "save_clicked", "load_clicked", "options_clicked" })
	step(0, function() cmd("disconnect") end)
	step(12000, function() cmd("main_menu on") end)
	shot("menu", 6000)
	step(0, function() cmd("dar_ui_dialog mods") end)
	shot("menu_mods", 2500)
	step(0, function() cmd("dar_ui_key kESCAPE") end)
	step(1200, function() end)
	windows("menu_", { "options_clicked", "load_clicked", "new_stalker_game" })
end

-- The last one: its steps are known once it is open.
if part("options") then
	dialog("options", function()
		local made = ui_mm_opt_main.options_dialog()
		made:SetCurrentValues()
		return made
	end)
	step(0, function()
		-- The pages are what the file says: each is asked for by its name.
		local pages = {}
		for name in pairs(dlg.pages.pages) do pages[#pages + 1] = name end
		table.sort(pages)
		for _, page in ipairs(pages) do
			step(0, function()
				dlg.tab:SetActiveTab(page)
				dlg:OnTabChange()
			end)
			shot("options_" .. page)
			-- The end of a page with the button, then the rows under it.
			local folded = dlg.pages.pages[page]
			if folded.more then
				step(0, function() folded.list:ScrollToEnd() end)
				shot("options_" .. page .. "_end")
				step(0, function() dlg.pages:show_rest(folded, true) end)
				shot("options_" .. page .. "_more")
			end
		end
	end)
end

-- The directional pad goes down every page of the options, or qa_page alone: each step leads lower, to the last row. Then the
-- right stick scrolls the page back, and down again pushed a third, two thirds and to its edge: the farther, the faster, never
-- back and without a jump.
local gauge -- called every frame
if qa_part and part("walk") then
	local function press(button)
		step(60, function() cmd("dar_pad " .. button .. " 1") end)
		step(40, function() cmd("dar_pad " .. button .. " 0") end)
	end
	step(0, function()
		dlg = ui_mm_opt_main.options_dialog()
		dlg:SetCurrentValues()
		dlg.owner = { ShowDialog = function() end, Show = function() end }
		dlg:ShowDialog(true)
		local function on() return dlg.pages.hot and dlg.pages.hot.id or "nothing" end
		local count = 0
		for _ in pairs(dlg.pages.pages) do count = count + 1 end
		step(500, function() end)
		press("a")
		for _ = 1, count do
			step(300, function()
				local name = dlg.pages.shown
				local page = dlg.pages.pages[name]
				if not page.whole and (not qa_page or qa_page == name) then
					local rows, deep, walked, back, before = {}, -1, 0, 0
					if page.more then dlg.pages:show_rest(page, true) end
					for _ = 1, #page.rows + 4 do
						rows[#rows + 1] = { 60, function()
							local at = GetCursorPosition().y + page.list:GetCurrentScrollPos()
							if qa_page then cmd("dar_ui_cursor") end
							if at < deep - 1 then
								back = back + 1
								printf(string.format("[qa] ! %s: from %s at %.0f up to %s at %.0f", name, before, deep, on(), at))
							end
							if at > deep + 1 then walked = walked + 1 end
							deep, before = at, on()
						end }
						rows[#rows + 1] = { 0, function() cmd("dar_pad dpdown 1") end }
						rows[#rows + 1] = { 40, function() cmd("dar_pad dpdown 0") end }
					end
					-- The right stick takes the list to its top and changes nothing it meets.
					rows[#rows + 1] = { 0, function() cmd("dar_pad righty -1") end }
					rows[#rows + 1] = { 1200, function() cmd("dar_pad righty 0") end }
					rows[#rows + 1] = { 60, function()
						printf(string.format("[qa] walk %s: %d rows, %d steps down, %d up, ends on %s, scrolled back to %d%s", name, #page.rows,
							walked, back, before, page.list:GetCurrentScrollPos(), dlg.pages:changed() and ", ! a value changed" or ""))
					end }
					for _, push in ipairs({ 0.35, 0.65, 1 }) do
						local was, jump, back_by, frames_seen
						rows[#rows + 1] = { 300, function()
							page.list:SetScrollPos(0)
							was, jump, back_by, frames_seen = 0, 0, 0, 0
							gauge = function()
								local at = page.list:GetCurrentScrollPos()
								jump, back_by, frames_seen = math.max(jump, at - was), math.max(back_by, was - at), frames_seen + 1
								was = at
							end
							cmd("dar_pad righty " .. push)
						end }
						rows[#rows + 1] = { 500, function() cmd("dar_pad righty 0") end }
						rows[#rows + 1] = { 400, function()
							gauge = nil
							printf(string.format("[qa] scroll %s pushed %.2f: %d units in half a second, %d frames, at most %d a frame, back by %d, on %s",
								name, push, was, frames_seen, jump, back_by, on()))
						end }
					end
					insert(rows)
				end
			end)
			press("rightshoulder")
		end
	end)
end

local last, over = 0, false
local function on_update()
	if not db.actor and qa_part ~= "menu" then return end
	frames = frames + 1
	if frames < 90 then return end
	if gauge then gauge() end
	local now = time_global_async() -- goes on in the pause
	if steps[current] then
		if current > 1 and now - last < steps[current][1] then return end
		last, current = now, current + 1
		steps[current - 1][2]()
	elseif not over then
		over = true
		printf(string.format("[qa] the player is %s", db.actor:character_name()))
		printf(string.format("[qa] interface DONE, %d shot(s)", shots))
		printf("DA_WATER_PROBE_DONE")
		cmd("flush")
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
	-- The menu stands over a paused game: its own update carries the steps on.
	local update = ui_main_menu.main_menu.Update
	function ui_main_menu.main_menu:Update()
		if update then update(self) else CUIScriptWnd.Update(self) end
		pause = self
		on_update()
	end
	-- The menu gives its place to the window it opens.
	if qa_part == "menu" then
		for _, class in ipairs({ ui_save_dialog.save_dialog, ui_load_dialog.load_dialog, ui_mm_opt_main.options_dialog,
			ui_mm_faction_select.faction_ui }) do
			local own = class.Update
			class.Update = function(self)
				if own then own(self) else CUIScriptWnd.Update(self) end
				on_update()
			end
		end
	end
end

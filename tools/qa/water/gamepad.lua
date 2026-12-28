-- The gamepad in the real game, played by dar_pad: a shot and the reload, aiming and the lens, the weapon wheel, the
-- inventory, the PDA, the options with the gamepad's rows and key column, and the keyboard on the screen.
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name gamepad -Scenario gamepad -Save <any> -WindowShots -Seconds 90
--       -Globals 'qa_pad = "xbox"'
local passed, total, frames = 0, 0, 0 -- the shots are of the window: the stand grabs it from outside
local dlg, edit, before

local function cmd(s) get_console():execute(s) end
local function pad(s) cmd("dar_pad " .. s) end
local function check(step, ok, detail)
	total = total + 1
	if (ok) then passed = passed + 1 end
	printf("[qa] %s %s %s", step, ok and "PASS" or "FAIL", tostring(detail or ""))
	cmd("flush")
end
local shots = 0
local function shot(name)
	shots = shots + 1
	printf(string.format("[qa] SHOT %02d_%s", shots, name))
	cmd("flush")
end

local steps = {}
local function step(wait, fn) steps[#steps + 1] = { wait, fn } end
-- A button let go of the way a thumb does it.
local function tap(button, wait)
	step(wait or 100, function() pad(button .. " 1") end)
	step(90, function() pad(button .. " 0") end)
end
local function menu_mode()
	local am = ActorMenu.get_actor_menu()
	return am and am:IsShown() and am:GetMenuMode() or 0
end

step(0, function() pad("connect " .. (qa_pad or "xbox")) end)
tap("b", 1200)
tap("b", 700)
step(300, function()
	check("in-use", gamepad_in_use())
	before = db.actor:active_slot()
	pad("leftshoulder 1")
end)
-- The wheel: held open, up is the main weapon.
step(500, function() pad("righty -1") end)
step(500, function() shot("wheel") end)
step(1200, function() pad("leftshoulder 0"); pad("righty 0") end)
step(3500, function()
	check("wheel-took", db.actor:active_slot() == 3, before .. " -> " .. db.actor:active_slot())
	-- The wheel took what the save keeps there: the shot wants a gun with rounds in it.
	for _, slot in ipairs({ db.actor:active_slot(), 2, 3 }) do
		local w = db.actor:item_in_slot(slot)
		if w and w:get_ammo_in_magazine() > 0 and system_ini():r_float_ex(w:section(), "fire_distance", 0) > 20 then
			db.actor:activate_slot(slot)
			break
		end
	end
end)
step(2500, function()
	local w = db.actor:active_item()
	before = w and w.get_ammo_in_magazine and w:get_ammo_in_magazine() or 0
	pad("lefttrigger 1")
end)
step(900, function()
	shot("aim")
end)
step(1100, function()
	-- What the gun holds as the trigger goes down: a shotgun may still have been taking its shells until now.
	local w = db.actor:active_item()
	if w then printf("[qa] gun %s: %s round(s), state %s", w:section(), w:get_ammo_in_magazine(), w:get_state()) end
	pad("righttrigger 1")
end)
step(150, function() pad("righttrigger 0"); pad("lefttrigger 0") end)
step(500, function()
	local w = db.actor:active_item()
	check("shoots", w and w:get_ammo_in_magazine() < before, before .. " -> " .. tostring(w and w:get_ammo_in_magazine()))
end)
-- The inventory: steps between items, the hints at the bottom, the context menu.
tap("rightshoulder", 300)
step(3400, function() check("inventory", menu_mode() == 1, menu_mode()) end)
tap("dpdown")
tap("dpright")
step(900, function() shot("inventory") end)
tap("x", 1200)
step(500, function() shot("actions") end)
tap("b", 1200)
tap("b", 300)
step(900, function() check("inventory-closed", menu_mode() == 0) end)
-- The PDA.
tap("back")
step(2600, function() shot("pda") end)
tap("rightshoulder", 1200)
step(900, function() shot("pda_tab") end)
tap("b", 1200)
tap("b", 900)
-- The options: the gamepad's rows, then the key list.
step(1500, function()
	dlg = ui_mm_opt_main.options_dialog()
	dlg.owner = { ShowDialog = function() end, Show = function() end }
	dlg:SetCurrentValues()
	dlg:ShowDialog(true)
	dlg.tab:SetActiveTab("gamepad")
	dlg:OnTabChange()
end)
step(500, function()
	check("rows", dlg.pages.rows.pad_assist and dlg.pages.rows.kb_weapon_wheel)
	shot("options")
end)
step(1200, function() dlg.pages.pages.gamepad.list:SetScrollPos(420) end)
step(400, function() shot("keys") end)
step(1200, function() dlg:HideDialog() end)
-- The keyboard on the screen.
step(400, function()
	dlg = ui_save_dialog.save_dialog()
	dlg:ShowDialog(true)
	edit = dlg.editbox
	edit:CaptureFocus(true)
end)
tap("dpright", 500)
tap("a")
tap("dpdown")
tap("a")
step(500, function()
	check("types", #edit:GetText() >= 2, edit:GetText())
	shot("keyboard")
end)
step(1200, function()
	dlg:HideDialog()
	pad("disconnect")
	printf(string.format("[qa] gamepad DONE %d/%d", passed, total))
	printf("DA_WATER_PROBE_DONE")
	cmd("flush")
end)

local current, t0 = 1, 0
local function on_update()
	if not db.actor then return end
	frames = frames + 1
	if frames < 90 or not steps[current] then return end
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

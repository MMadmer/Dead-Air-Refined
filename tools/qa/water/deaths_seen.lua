-- Who learns of a death near the player, what is left of a save that is deleted, the anomalous zones without a way for
-- their artefacts, and both faces of the comparison of items.
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name deaths-seen -Scenario deaths_seen -Save <a save beside people> -WindowShots
--
-- Two people are killed by the player: the first while nobody else has him in sight, the second before the eyes of
-- another. What everybody around knows of it is written out (life_who).
-- qa_part = "deaths" (deaths, save, zones, compare; several by a space): all of it without it.
local steps, current, last, frames = {}, 1, 0, 0

local function cmd(s) get_console():execute(s) end
local function say(...) printf("[qa] " .. string.format(...)) cmd("flush") end
local function step(wait, fn) steps[#steps + 1] = { wait, fn } end
local function part(name) return not qa_part or (" " .. qa_part .. " "):find(" " .. name .. " ", 1, true) end
local function shot(name)
	step(700, function() say("SHOT %s", name) end)
	step(1300, function() end)
end

local function eyes_on(victim)
	local count = 0
	for id, storage in pairs(db.storage) do
		local npc = storage.object
		if id ~= 0 and npc and IsStalker(npc) and npc:alive() and npc:id() ~= victim:id() and npc:see(victim) then
			count = count + 1
		end
	end
	return count
end

-- Tried twice a second, for so long somebody else has to look at the one who is killed.
local killed, tries = {}, 40
local function kill(seen)
	local people = 0
	for id, storage in pairs(db.storage) do
		local npc = storage.object
		if id ~= 0 and npc and IsStalker(npc) and npc:alive() and not killed[id] then
			people = people + 1
			local eyes = eyes_on(npc)
			if (eyes > 0) == seen then
				killed[id] = true
				say("killed %s (%d), %d look at him", npc:name(), id, eyes)
				npc:kill(db.actor)
				table.insert(steps, current, { 2500, function() cmd("life_who " .. id) end })
				for other in pairs(db.storage) do
					local one = level.object_by_id(other)
					if other ~= 0 and other ~= id and one and IsStalker(one) and one:alive() then
						table.insert(steps, current + 1, { 0, function() cmd("life_who " .. other) end })
					end
				end
				return
			end
		end
	end
	tries = tries - 1
	if tries > 0 then
		table.insert(steps, current, { 500, function() kill(seen) end })
	else
		say("%d people, nobody to kill %s", people, seen and "before the eyes of another" or "alone")
	end
end

local function files_of(name)
	local list = getFS():file_list_open_ex("$game_saves$", bit_or(FS.FS_ListFiles, FS.FS_RootOnly), name .. ".*")
	local names = {}
	for i = 0, list:Size() - 1 do names[#names + 1] = list:GetAt(i):NameFull() end
	return #names .. " " .. table.concat(names, ", ")
end

step(0, function() cmd("g_god on") end)
if part("deaths") then
	step(3000, function() kill(false) end)
	step(3000, function() kill(true) end)
end

if part("save") then
	step(0, function() cmd("save qa_deleted") end)
	step(5000, function() cmd("save qa_deleted") end)
	step(5000, function()
		say("files of the save: %s", files_of("qa_deleted"))
		ui_load_dialog.delete_save_game("qa_deleted")
		say("files after it is deleted: %s", files_of("qa_deleted"))
	end)
end

if part("zones") then step(0, function()
	local zones, ways, lost = 0, 0, 0
	for _, zone in pairs(db.anomaly_by_name) do
		zones = zones + 1
		local artefact = (zone.artefacts_table[zone.cur_layer] or {})[1]
		if artefact then
			table.insert(zone.path_table[zone.cur_layer], 1, "qa_a_way_no_spawn_has")
			for _ = 1, 3 do
				zone.forced_spawn_override, zone.forced_artefact = true, artefact
				zone:spawn_artefact_randomly()
			end
		end
		for _, layer in pairs(zone.path_table) do
			for _, way in pairs(layer) do
				ways = ways + 1
				if not level.patrol_path_exists(way) then lost = lost + 1 end
			end
		end
	end
	say("zones %d, ways %d, of them not in the spawn %d", zones, ways, lost)
end) end

-- So many columns that a number stands alone in each of them, after the two.
local function compare(sections, name)
	for _, section in ipairs(sections) do
		step(400, function()
			cmd("dar_ui_cursor_item " .. section)
			cmd("dar_ui_click middle")
		end)
	end
	step(300, function() cmd("dar_ui_key v") end)
	shot(name .. "_use")
	-- The middle of the second tab, on a screen of 16:9.
	step(0, function() cmd("dar_ui_click left 288 112") end)
	shot(name .. "_sale")
	step(0, function() cmd("dar_ui_key escape") end)
end

if part("compare") then
	local few, more = { "wpn_ak74", "wpn_abakan" }, { "wpn_ak74u", "wpn_groza", "wpn_val", "wpn_l85", "wpn_g36" }
	step(0, function()
		for _, sections in ipairs({ few, more }) do
			for _, section in ipairs(sections) do
				alife():create(section, db.actor:position(), db.actor:level_vertex_id(), db.actor:game_vertex_id(), 0)
			end
		end
	end)
	step(2500, function() cmd("dar_ui_open inventory") end)
	step(1000, function() end)
	compare(few, "1_two")
	compare(more, "2_seven")
	-- The last rows, by the stick of a pad.
	step(300, function() cmd("dar_ui_key v") end)
	step(300, function() cmd("dar_pad connect xbox") end)
	step(300, function() cmd("dar_pad righty 1") end)
	step(1500, function() cmd("dar_pad righty 0") end)
	shot("3_end")
end

local function on_update()
	frames = frames + 1
	if frames < 90 then return end
	local now = time_global_async()
	if current and steps[current] then
		if current > 1 and now - last < steps[current][1] then return end
		last, current = now, current + 1
		steps[current - 1][2]()
	elseif current then
		current = false
		say("DONE")
		printf("DA_WATER_PROBE_DONE")
		cmd("flush")
	end
end

function on_game_start() RegisterScriptCallback("actor_on_update", on_update) end

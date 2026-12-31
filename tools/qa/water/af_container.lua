-- Containers (docs/dead-air/CONTAINERS.md): an artefact goes into one and is still itself, whoever looks for it finds it in the
-- four steps of the search, it is handed over from inside, works on the belt behind the shield, a pair of before 1.7.0 comes
-- apart, a box of a module holds medicine, and all of it is there after a save and a load. The rig's actor has things of his own:
-- the artefact is one he has none of.
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name containers -Scenario af_container -Save fogqa -Module qa_container -WindowShots
--   tools\qa\stand\Invoke-Stand.ps1 -Name containers-load -Scenario af_container -Save qa_containers -Module qa_container `
--       -Globals 'qa_phase = "load"'
-- (The lead box is two cells high and has never had a place on the belt; the one worn is another.)
local CON, WORN, BOX, SUIT, DRUG = "lead_box", "af_iam", "qa_medicine_box", "qa_belt_outfit", "medkit"
local SAVE = "qa_containers"
local ART

local passed, total = 0, 0
local ids = {} -- by a name of this file

local function cmd(line) get_console():execute(line) end

local function say(line)
	printf("%s", line)
	cmd("flush")
end

local function check(step, ok, detail)
	total = total + 1
	if ok then passed = passed + 1 end
	say(string.format("AFQA: %s %s %s", step, ok and "PASS" or "FAIL", tostring(detail or "")))
end

local function done()
	say(string.format("AFQA: DONE %d/%d", passed, total))
	say("DA_WATER_PROBE_DONE")
end

local function thing(name) return level.object_by_id(ids[name]) end

local function make(name, section, parent)
	local a = db.actor
	ids[name] = alife():create(section, a:position(), a:level_vertex_id(), a:game_vertex_id(), parent or a:id()).id
end

local function holder_of(name)
	local object = thing(name)
	local parent = object and object:parent()
	return parent and parent:id()
end

local function carried(name) return holder_of(name) == db.actor:id() end
local function inside(name, container) return holder_of(name) == ids[container] end
local function count() return dead_air_x64_af_container.count(ART) end
local function counted(number) return xr_conditions.actor_has_item_count(db.actor, nil, { ART, tostring(number) }) == true end

local function found()
	local object = db.actor:object(ART)
	return object and object:id()
end

local function take_one() xr_effects.remove_item(nil, nil, { ART, 1 }) end

local function inventory()
	local menu = ActorMenu.get_actor_menu()
	if menu:IsShown() or not _G.da_before_inventory or _G.da_before_inventory() then get_hud():ShowActorMenu() end
end

local function shielded(artefact)
	return utils.clamp(artefact:get_artefact_radiation() + system_ini():r_float(artefact:container():section(), "antirad"), 0, 1)
end

local before = {} -- what is measured before something moves

local MAKE = {
	{ 0, function()
		for _, section in ipairs({ "af_medusa", "af_soul", "af_gravi", "af_blood", "af_cristall_flower" }) do
			if system_ini():section_exist(section .. "_" .. CON) and dead_air_x64_af_container.count(section) == 0 then
				ART = section
				break
			end
		end
		say("AFQA-info: the artefact is " .. tostring(ART))
		check("rules", item_container.is_container(CON) and not item_container.is_container(ART)
			and item_container.fits(CON, ART) and not item_container.fits(CON, DRUG) and not item_container.fits(CON, CON))
		check("rules-of-a-module", item_container.is_container(BOX) and item_container.fits(BOX, DRUG)
			and not item_container.fits(BOX, ART), "the module qa_container is on the stand")
		-- The belt is for the things of this scenario.
		local hanging = {}
		db.actor:iterate_belt(function(_, item) hanging[#hanging + 1] = item end, nil)
		for _, item in ipairs(hanging) do db.actor:move_to_ruck(item) end
		local worn = db.actor:item_in_slot(7)
		if worn then db.actor:move_to_ruck(worn) end
		make("a", ART)
		make("con", CON)
		make("suit", SUIT)
	end },

	{ 3000, function()
		check("empty", thing("con"):contents_count() == 0 and thing("con"):can_hold(thing("a")))
		before.weight = db.actor:get_total_weight()
		check("put-inside", thing("con"):put_inside(thing("a")))
	end },
	{ 1000, function()
		local a, con = thing("a"), thing("con")
		check("lies-inside", inside("a", "con") and a:container():id() == con:id() and con:contents_count() == 1)
		check("is-itself", a:section() == ART and carried("con"))
		check("full", not con:can_hold(a))
		check("weighs-the-same", math.abs(db.actor:get_total_weight() - before.weight) < 0.01, db.actor:get_total_weight())
		check("found-inside", found() == ids.a)
		check("counter", counted(1) and not counted(2) and count() == 1)
		local item = db.actor:object(ART .. "_" .. CON)
		check("found-as-the-pair", item ~= nil and item:id() == ids.con)
		db.actor:transfer_item(a, db.actor)
	end },
	{ 1500, function()
		check("handed-over", carried("a") and carried("con") and thing("con"):contents_count() == 0)
		thing("con"):put_inside(thing("a"))
		db.actor:move_to_slot(thing("suit"), 7)
		make("b", ART)
		make("d", ART)
		make("e", ART)
		make("con_worn", WORN)
	end },

	-- The four steps: b loose, a in a container, d on the belt, e in a container on the belt.
	{ 3000, function()
		check("suit-is-on", db.actor:item_in_slot(7) ~= nil and db.actor:item_in_slot(7):id() == ids.suit)
		thing("con_worn"):put_inside(thing("e"))
		inventory()
	end },
	{ 4000, function()
		check("inventory-is-open", ActorMenu.get_actor_menu():IsShown())
		local menu = ActorMenu.get_actor_menu()
		check("belt-takes-both", menu:ToBelt(thing("d"), false) and menu:ToBelt(thing("con_worn"), false),
			db.actor:belt_count() .. " there")
	end },
	{ 1500, function()
		local loose, box = db.actor:is_on_belt(thing("d")), db.actor:is_on_belt(thing("con_worn"))
		check("on-the-belt", loose and box and inside("e", "con_worn"), string.format("%s %s", tostring(loose), tostring(box)))
		say("[qa] SHOT 01")
		ActorMenu.get_actor_menu():open_container(thing("con"))
	end },
	{ 1500, function() say("[qa] SHOT 02") end },
	{ 1500, function()
		ActorMenu.get_actor_menu():HideDialog()
		local order = dead_air_x64_af_container.items_of(db.actor, ART)
		local names = {}
		for _, item in ipairs(order) do names[#names + 1] = item:id() end
		check("the-order", #order == 4 and names[1] == ids.b and names[2] == ids.a and names[3] == ids.d and names[4] == ids.e,
			table.concat(names, " "))
		check("counts-all-four", counted(4) and not counted(5))
		-- The rig's actor may have containers of his own.
		local pack = has_alife_info("perk_lead_backpack") and 0.3 or 1
		local other = dead_air_x64_af_container.radiation_inside() - pack * (shielded(thing("a")) + shielded(thing("e")))
		check("the-shield", other > -0.0001, string.format("%.4f besides the two", other))
		check("first-the-loose-one", found() == ids.b)
		take_one()
	end },
	{ 1500, function()
		check("then-the-one-in-a-container", thing("b") == nil and found() == ids.a)
		take_one()
	end },
	{ 1500, function()
		check("the-container-stays", thing("a") == nil and carried("con") and thing("con"):contents_count() == 0)
		check("then-the-one-on-the-belt", found() == ids.d)
		take_one()
	end },
	{ 1500, function()
		check("then-the-one-in-a-container-there", thing("d") == nil and found() == ids.e)
		check("taken-out", thing("con_worn"):take_out(thing("e")))
	end },
	{ 1500, function()
		check("the-emptied-one-leaves-the-belt", carried("e") and carried("con_worn") and not db.actor:is_on_belt(thing("con_worn")))
		take_one()
		make("pair", ART .. "_" .. CON)
		make("box", BOX)
	end },

	{ 3000, function()
		check("nothing-is-left", thing("e") == nil)
		local pair = db.actor:object(ART .. "_" .. CON)
		check("the-pair-came-apart", pair ~= nil and pair:section() == CON and pair:contents_count() == 1 and count() == 1)
		ids.pair, ids.kept = pair and pair:id(), found()
		check("empty-box", thing("box") ~= nil and thing("box"):contents_count() == 0)
		make("drug", DRUG, ids.box)
		make("loose_drug", DRUG)
	end },
	{ 3000, function()
		check("made-inside", inside("drug", "box") and thing("box"):contents_count() == 1)
		check("no-artefact-in-it", not thing("box"):can_hold(db.actor:object(ART)))
		check("one-more", thing("box"):put_inside(thing("loose_drug")))
	end },
	{ 1500, function()
		check("two-in-it", thing("box"):contents_count() == 2 and inside("loose_drug", "box"))
		utils.save_var(db.actor, "qa_container_art", ART)
		for _, name in ipairs({ "pair", "kept", "box", "drug", "loose_drug" }) do
			utils.save_var(db.actor, "qa_container_" .. name, ids[name])
		end
		cmd("save " .. SAVE)
	end },
	{ 6000, function()
		check("saved", getFS():exist("$game_saves$", SAVE .. ".scop") ~= nil)
		done()
	end },
}

local LOAD = {
	{ 1000, function()
		ART = utils.load_var(db.actor, "qa_container_art")
		for _, name in ipairs({ "pair", "kept", "box", "drug", "loose_drug" }) do
			ids[name] = utils.load_var(db.actor, "qa_container_" .. name)
		end
		check("the-pair-is-there", carried("pair") and inside("kept", "pair") and found() == ids.kept)
		check("the-box-is-there", carried("box") and inside("drug", "box") and inside("loose_drug", "box"))
		take_one()
	end },
	{ 1500, function()
		check("taken-after-the-load", thing("kept") == nil and carried("pair") and thing("pair"):contents_count() == 0)
		done()
	end },
}

-- A bare name nobody set is an error.
local named, phase = pcall(function() return qa_phase end)
local steps = named and phase == "load" and LOAD or MAKE
local number, frames, since = 1, 0, nil

local function on_update()
	if not db.actor then return end
	frames = frames + 1
	if frames < 60 then return end
	since = since or time_global()
	local step = steps[number]
	if not step or time_global() - since < step[1] then return end
	number, since = number + 1, time_global()
	step[2]()
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

-- NQ runtime headless tests (test tooling, not shipped). Run:
--   python tools\nq\run_lua.py tools\nq\test_examples.lua [-v]
-- Drives the three example quests of the in-game check (tools\qa\nq\module) plus the broken
-- fixtures through the mock engine and asserts the state machine, persistence and validation.

local HERE = string.match(arg[0], "^(.*)[\\/][^\\/]+$") or "."
local REPO = HERE .. "\\..\\.."
local SCRIPTS = REPO .. "\\packaging\\dead-air-x64\\compatibility\\gamedata\\scripts"
local CONFIG = REPO .. "\\packaging\\dead-air-x64\\compatibility\\gamedata\\configs"
local EXAMPLES = REPO .. "\\tools\\qa\\nq\\module\\quests"
local FIXTURES = HERE .. "\\fixtures"
local verbose = arg[1] == "-v"

local mock = dofile(HERE .. "\\mock_engine.lua")

local passed, failed = 0, 0
local function check(cond, msg)
	if (cond) then
		passed = passed + 1
		if (verbose) then io.write("  ok   ", msg, "\n") end
	else
		failed = failed + 1
		io.write("  FAIL ", msg, "\n")
	end
	return cond
end

local function section(name)
	io.write("== ", name, "\n")
end

local function fail_dump()
	io.write("---- last log lines:\n")
	local from = math.max(1, #mock.log - 40)
	for i = from, #mock.log do io.write(mock.log[i], "\n") end
end

local MODS = {
	{ id = "mod_a", root = EXAMPLES,
		files = { ["linear_fetch.nqasset"] = true, ["parallel_triggers.nqasset"] = true, ["dialog_branching.nqasset"] = true } },
	{ id = "mod_b", root = FIXTURES .. "\\mod_b" },
}

local wolf					-- Wolf's game object (story id esc_2_12_stalker_wolf), created by setup()

local function setup(opts)
	opts = opts or {}
	mock.setup({
		scripts_dir = SCRIPTS, config_dir = CONFIG, appdata_dir = HERE,
		modules = opts.modules or MODS, verbose = verbose,
	})
	mock.fresh()
	mock.add_smart("esc_smart_terrain_2_12", 100, 0, 100, 1, 20)
	mock.add_smart("esc_smart_terrain_3_16", -200, 0, 50, 1, 20)
	wolf = mock.add_npc("esc_2_12_stalker_wolf", "esc_2_12_stalker_wolf", { community = "stalker", name = "Wolf", profile = "esc_wolf" })
end

local UID_A, UID_B, UID_C = "mod_a.linear_fetch", "mod_a.parallel_triggers", "mod_a.dialog_branching"
local D_MEET, D_REPORT = "nq." .. UID_C .. ".meet", "nq." .. UID_C .. ".report"
local T_BREAD = "nq." .. UID_A .. ".bring_bread"

local function has(list, v)
	for _, x in ipairs(list or {}) do if (x == v) then return true end end
	return false
end

local function task_news(kind, id)
	for _, n in ipairs(mock.news) do
		if (n.task == kind and n.id == id) then return n end
	end
	return nil
end

local function task_news_count(kind, id)
	local n = 0
	for _, news in ipairs(mock.news) do
		if (news.task == kind and news.id == id) then n = n + 1 end
	end
	return n
end

-- ============================================================================ (a) linear_fetch
section("(a) linear_fetch: start -> fetch -> reward -> end")
setup()
mock.first_update()
local core = xms_nq
check(core.is_ready(), "runtime initialised")
local Q, order, invalid = core.quests()
check(Q[UID_A] and Q[UID_B] and Q[UID_C], "three example quests loaded")
check(#invalid == 5, "five invalid fixtures (" .. #invalid .. ")")
check(Q["mod_b.ok_manual"] ~= nil, "valid quest next to broken ones still loads")
check(mock.has_callback("actor_on_update"), "callbacks registered when quests exist")
local qs = core.quest_state(UID_A)
check(qs and qs.status == "active", "linear_fetch active")
check(qs.tokens.fetch ~= nil and qs.tokens.fetch.b == true, "token waits on fetch")
check(qs.done.start == "trigger.start" and qs.done.intro == nil, "trigger.start done marked with its kind, flow.step passed")
check(mock.news_has(mock.cp("Новичкам на Кордоне нужен хлеб")), "intro news.tip sent (cp1251)")
-- task.give: CGameTask in the actor registry, runtime status, PDA news
local tb = mock.task_by_id(T_BREAD)
check(tb ~= nil and tb:get_state() == task.in_progress, "task.give created the PDA task (in progress)")
check(tb and tb:get_title() == mock.cp("Хлеб для новичков") and tb:get_type() == task.additional, "task title (cp1251) and type")
check(tb and tb:get_icon_name() == "ui_pda2_mtask_overlay", "default task icon")
check(qs.tasks.bring_bread == "active", "qs.tasks = active")
check(task_news_count("new", T_BREAD) == 1, "task.give emits one new-task notification")
check(mock.count_items("bread") == 0, "no bread yet")
mock.add_item("bread", true)
mock.ticks(2)
qs = core.quest_state(UID_A)
check(qs.tokens.fetch ~= nil, "one bread is not enough")
mock.add_item("bread", true)
mock.ticks(2)
qs = core.quest_state(UID_A)
check(qs.tokens.fetch == nil, "fetch completed after 2 bread")
check(qs.status == "completed", "quest completed by flow.end (" .. tostring(qs.status) .. ")")
check(mock.count_items("bread") == 0, "reward took the bread (item.take)")
check(mock.count_items("medkit") == 1, "reward gave a medkit (item.give)")
check(db.actor:money() == 1500, "money.give +500 (" .. db.actor:money() .. ")")
check(mock.news_has(mock.cp("Держи аптечку")), "reward news.tip sent")
check(mock.relocated("in", "medkit") == 1, "relocate news for medkit")
check(qs.tasks.bring_bread == "completed", "task.complete -> qs.tasks completed")
check(mock.task_by_id(T_BREAD):get_state() == task.completed, "PDA task state completed")
check(task_news_count("complete", T_BREAD) == 1, "task.complete emits one completion notification")
check(mock.save_calls == 0, "nothing is encoded while nobody saves (" .. mock.save_calls .. ")")
mock.save()
check(mock.save_calls == 1 and mock.blobs["xms.nq"] ~= nil, "a save takes the state blob under xms.nq")
if (failed > 0) then fail_dump() end

-- ============================================================================ (b1) parallel_triggers
section("(b1) parallel_triggers: timer/reach/join, medkit trigger, bread -> kill -> signal, wait.any timeout")
setup()
mock.deleted["mod_a/linear_fetch.nqasset"] = true	-- keep linear_fetch from eating the bread
mock.first_update()
core = xms_nq
qs = core.quest_state(UID_B)
check(qs and qs.status == "active", "parallel_triggers active")
check(qs.tokens.timer and qs.tokens.reach and not qs.tokens.join, "timer and reach wait, join not yet")
local smart = mock.smarts["esc_smart_terrain_2_12"]
check(mock.spots[smart.id .. "|secondary_task_location"] == nil, "no spot_task = the reach node leaves the map alone")
-- timer: 30 game minutes
mock.advance_game(20 * 60)
mock.ticks(1)
check(core.quest_state(UID_B).tokens.timer ~= nil, "timer still waiting at 20 min")
mock.advance_game(11 * 60)
mock.ticks(2)
qs = core.quest_state(UID_B)
check(qs.tokens.timer == nil, "timer done after 31 game minutes")
check(qs.joins.join and next(qs.joins.join) ~= nil, "join counted the first arrival")
check(qs.tokens.arrived == nil and not mock.news_has(mock.cp("Обе дороги сошлись")), "join still waiting for reach")
-- reach: walk into the smart radius
mock.move_actor(105, 0, 100)
mock.ticks(2)
qs = core.quest_state(UID_B)
check(qs.tokens.reach == nil, "reach done inside the smart radius")
check(mock.news_has(mock.cp("Обе дороги сошлись")), "join fired -> arrived news")
check(mock.spots[smart.id .. "|secondary_task_location"] == nil, "reach removed its map spot")
check(qs.joins.join == nil, "join counter reset")
-- medkit trigger (event.item_taken, once)
mock.add_item("medkit", true)
mock.ticks(2)
qs = core.quest_state(UID_B)
check(qs.vars.medkit_seen == true, "medkit trigger set var")
check(mock.news_count(mock.cp("Кабаны кусаются")) == 1, "medkit note once")
check(qs.fired.on_medkit == 1, "fired counter = 1")
mock.add_item("medkit", true)
mock.ticks(2)
check(mock.news_count(mock.cp("Кабаны кусаются")) == 1, "non-repeat trigger does not fire twice")
-- bread trigger (has_item >= 3, polled) -> objective.kill{spawn}
mock.add_item("bread") mock.add_item("bread")
mock.ticks(2)
qs = core.quest_state(UID_B)
check(qs.tokens.hunt == nil, "2 bread: on_bread not fired")
mock.add_item("bread")
mock.ticks(2)
qs = core.quest_state(UID_B)
check(qs.tokens.hunt ~= nil and qs.tokens.hunt.b == true, "3 bread: hunt (objective.kill) waiting")
check(qs.status == "active", "quest still active")
local boars = qs.refs.boars and mock.se[qs.refs.boars.id]
check(boars ~= nil and boars._section == "simulation_boar" and boars.scripted_target == "esc_smart_terrain_3_16", "objective.kill spawned the squad on the smart with hold")
check(qs.tokens.hunt.w.id == qs.refs.boars.id and qs.tokens.hunt.w.kind == "squad", "kill token remembers its squad")
check(mock.task_by_id("nq." .. UID_B .. ".hunt") ~= nil, "task.give in on_enter created the PDA task")
-- squad dies offline (no callbacks): the poll fallback finishes the objective
mock.squad_die_offline(boars)
mock.ticks(2)
qs = core.quest_state(UID_B)
check(qs.tokens.hunt == nil and qs.vars.hunted == true, "offline squad death -> hunt done -> hunted")
check(qs.tasks.hunt == "completed", "task.complete after the hunt")
check(db.actor:money() == 1700, "money.give +700")
check(mock.news_has(mock.cp("Сигнал получен")), "signal.send -> event.signal trigger -> note")
check(qs.tokens.race ~= nil, "wait.any waiting")
-- wait.any: 5 real seconds timeout -> flow.branch -> end_good (medkit_seen = true)
mock.ticks(10, 260)
qs = core.quest_state(UID_B)
check(qs.tokens.race ~= nil, "race still waiting at 2.6 s")
mock.ticks(12, 260)
qs = core.quest_state(UID_B)
check(qs.tokens.race == nil, "race timed out")
check(mock.news_has(mock.cp("аптечка не понадобилась")), "branch with_medkit -> end_good")
check(qs.status == "completed", "parallel_triggers completed")
if (failed > 0) then fail_dump() end

-- ============================================================================ (b2) parallel_triggers: item_used path -> else
section("(b2) parallel_triggers: wait.any by event.item_used, flow.branch else")
setup()
mock.deleted["mod_a/linear_fetch.nqasset"] = true
mock.first_update()
core = xms_nq
for _ = 1, 3 do mock.add_item("bread") end
mock.ticks(2)
qs = core.quest_state(UID_B)
check(qs.tokens.hunt ~= nil, "hunt waiting")
core.complete_external(UID_B, "hunt")	-- default pin
mock.ticks(2)
qs = core.quest_state(UID_B)
check(qs.tokens.race ~= nil, "race waiting after default-pin completion")
mock.add_item("medkit")	-- no item_take notification: medkit_seen stays false
mock.use_item("medkit")
mock.ticks(2)
qs = core.quest_state(UID_B)
check(qs.tokens.race == nil, "event.item_used resolved wait.any")
check(qs.vars.medkit_seen == false, "medkit_seen false")
check(qs.status == "completed" and not mock.news_has(mock.cp("аптечка не понадобилась")), "branch else -> end_plain")
if (failed > 0) then fail_dump() end

-- ============================================================================ (c) dialog_branching validation
section("(c) dialog_branching loads with 0 errors")
setup()
mock.first_update()
core = xms_nq
local qc = core.quest_def(UID_C)
check(qc ~= nil and qc.errors == 0, "dialog_branching valid (" .. tostring(qc and qc.errors) .. " errors)")
if (qc) then
	for _, p in ipairs(qc.problems) do io.write("  problem: ", xms_nq_load.problem_line(p), "\n") end
end
qs = core.quest_state(UID_C)
check(qs and qs.tokens.meet ~= nil, "token on the first dialog.topic")
local ol = xms_nq_load.outline(qc)
check(string.find(ol, "meet %(dialog.topic; npc=story:esc_2_12_stalker_wolf%)", 1) ~= nil, "outline shows the topic")
check(string.find(ol, "%[T%] start %(trigger.start%)", 1) ~= nil, "outline marks the trigger")
if (verbose) then io.write(ol, "\n") end
check(mock.dialogs_registered[D_MEET] ~= nil and mock.dialogs_registered[D_REPORT] ~= nil, "extension on_init registered both topic dialogs")
check(string.find(mock.dialogs_registered[D_MEET], "^xms_nq_dialog%.init_%x+$") ~= nil, "init function name is content-addressed (" .. tostring(mock.dialogs_registered[D_MEET]) .. ")")
check(type(mock.functor(mock.dialogs_registered[D_MEET])) == "function", "init function resolvable like the engine does")

-- ============================================================================ (d) save -> load round trip
section("(d) save/load round trip keeps tokens, vars and refs")
setup()
mock.first_update()
core = xms_nq
mock.add_item("bread", true)		-- linear_fetch: 1 of 2
mock.add_item("medkit", true)		-- parallel: medkit trigger fired -> var
mock.advance_game(10 * 60)
mock.ticks(3)
qs = core.quest_state(UID_B)
core.ref_set(qs, "probe", { id = 4242, kind = "object", section = "probe" })
mock.ticks(1)
mock.save()
local before = xms_nq_util.decode(mock.blobs["xms.nq"])
check(before.quests[UID_A].tokens.fetch ~= nil, "blob has the fetch token")
check(before.quests[UID_B].vars.medkit_seen == true, "blob has medkit_seen")
check(before.quests[UID_B].refs.probe.id == 4242, "blob has the ref")
check(before.quests[UID_B].tokens.timer.w.until_g ~= nil, "wait.timer deadline persisted")
local saves_before = mock.save_calls
mock.reload()
mock.first_update()
core = xms_nq
check(core.is_ready(), "re-initialised from the blob")
qs = core.quest_state(UID_A)
check(qs and qs.tokens.fetch ~= nil and qs.tokens.fetch.b == true, "fetch token restored")
qs = core.quest_state(UID_B)
check(qs.vars.medkit_seen == true and qs.fired.on_medkit == 1, "vars and fired restored")
check(qs.refs.probe and qs.refs.probe.id == 4242, "refs restored")
check(mock.sor:get("nq." .. UID_B .. ".probe") == 4242, "ref story id re-registered")
check(mock.save_calls == saves_before, "the load itself encodes nothing")
mock.save()
check(mock.save_calls == saves_before + 1, "the first save after a load takes the state though nothing has changed")
mock.save()
check(mock.save_calls == saves_before + 1, "and the next one what was encoded for it")
mock.ticks(1)
mock.save()
check(mock.save_calls == saves_before + 2, "a tick of an active quest is a change")
check(mock.spots[smart.id .. "|secondary_task_location"] == nil, "still no additive spot after a load")
-- and the game goes on: second bread completes the fetch
mock.add_item("bread", true)
mock.ticks(2)
check(core.quest_state(UID_A).status == "completed", "linear_fetch completes after load")
-- timer continues from the persisted deadline
mock.advance_game(21 * 60)
mock.ticks(2)
check(core.quest_state(UID_B).tokens.timer == nil, "timer expired after load using the saved deadline")
if (failed > 0) then fail_dump() end

-- ============================================================================ (e) broken assets
section("(e) broken assets: E003 / E007 without touching the others")
setup()
mock.first_update()
core = xms_nq
Q, order, invalid = core.quests()
local codes = {}
for _, q in ipairs(invalid) do
	for _, p in ipairs(q.problems) do codes[q.file .. ":" .. p.code] = true end
end
check(codes["broken_syntax.nqasset:E003"], "syntax error -> E003")
check(codes["code_outside.nqasset:E003"], "code outside strings -> E003")
check(codes["code_local.nqasset:E003"], "a local declaration that the empty environment cannot catch -> E003")
check(codes["bad_pin.nqasset:E007"], "undeclared pin / missing target / edge into trigger -> E007")
check(codes["bad_dialog.nqasset:E010"] and codes["bad_dialog.nqasset:E011"], "broken alternation -> E010, world edge into a phrase -> E011")
check(mock.dialogs_registered["nq.mod_b.bad_dialog.t"] == nil, "invalid quest registers no dialogs")
check(Q["mod_b.ok_manual"] ~= nil and core.quest_status("mod_b.ok_manual") == "inactive", "manual quest loaded and inactive")
check(mock.log_has("mod_b/broken_syntax.nqasset: E003"), "E003 logged with the file name")
-- console: activate the manual quest, custom lua runs
xms_nq_console.exec("activate mod_b.ok_manual")
mock.ticks(2)
qs = core.quest_state("mod_b.ok_manual")
check(qs and qs.status == "failed", "manual quest ran to flow.end{failed} (" .. tostring(qs and qs.status) .. ")")
check(qs and qs.vars.n == 10, "var.add then custom lua doubled n (" .. tostring(qs and qs.vars.n) .. ")")
check(mock.log_has("lua ran, n=10"), "nq.log from custom lua")
xms_nq_console.exec("list")
check(mock.log_has("mod_b/broken_syntax.nqasset INVALID"), "nq list shows INVALID")
xms_nq_console.exec("state mod_a.parallel_triggers")
check(mock.log_has("%[nq%] tokens: "), "nq state prints tokens")
xms_nq_console.exec("validate")
check(mock.log_has("validate: %d+ file%(s%)"), "nq validate summary")
xms_nq_console.exec("dump")
local f = io.open(HERE .. "\\nq_report.json", "rb")
check(f ~= nil, "nq dump wrote nq_report.json")
if (f) then local s = f:read("*a") f:close() check(string.find(s, '"uid": "mod_a.linear_fetch"', 1, true) ~= nil, "report lists quests") os.remove(HERE .. "\\nq_report.json") end
xms_nq_console.exec("debug 1")
mock.ticks(1)
xms_nq_console.exec("jump mod_a.linear_fetch reward")
mock.ticks(2)
check(core.quest_state(UID_A).status == "completed", "nq jump to reward -> flow.end")
check(mock.news_has("[nq] " .. UID_A .. ": enter reward"), "debug mode mirrors transitions to PDA news")
if (failed > 0) then fail_dump() end

-- ============================================================================ (f) hash mismatch reconciliation
section("(f) graph changed between sessions: token on a removed node is dropped")
setup()
mock.first_update()
core = xms_nq
qs = core.quest_state(UID_A)
check(qs.tokens.fetch ~= nil, "fetch token before the change")
local original = xms.read_file("mod_a", "linear_fetch.nqasset")
local changed = string.gsub(original, '"fetch"', '"fetch2"')	-- node id and the edge into it
check(changed ~= original, "fixture patched")
mock.overrides["mod_a/linear_fetch.nqasset"] = changed
mock.reload()
mock.first_update()
core = xms_nq
qs = core.quest_state(UID_A)
check(qs ~= nil and qs.tokens.fetch == nil, "stale token dropped")
check(mock.log_has("token on fetch dropped"), "drop logged")
check(qs.hash == core.quest_def(UID_A).hash, "hash updated")
check(qs.status == "completed", "no tokens and no armed triggers -> implicit completion")
mock.overrides = {}
-- nq reload with an unchanged asset keeps everything
setup()
mock.first_update()
core = xms_nq
mock.add_item("bread", true)
mock.ticks(2)
xms_nq_console.exec("reload")
qs = core.quest_state(UID_A)
check(qs.tokens.fetch ~= nil and qs.tokens.fetch.b == true, "reload keeps the waiting token")
mock.add_item("bread", true)
mock.ticks(2)
check(core.quest_state(UID_A).status == "completed", "quest continues after reload")
if (failed > 0) then fail_dump() end

-- ============================================================================ (g) zero cost / disabled engine
section("(g) no quests -> no callbacks; missing xms.list_files -> disabled with one line")
setup()
mock.first_update()
check(mock.has_callback("actor_on_update"), "actor_on_update registered with quests")
mock.opts.modules = {}
xms_nq.reload()
check(not mock.has_callback("actor_on_update"), "callbacks removed when reload leaves no quests")
setup({ modules = {} })
mock.first_update()
core = xms_nq
check(core.is_ready(), "ready with zero quests")
check(not mock.has_callback("actor_on_update"), "actor_on_update not registered without quests")
mock.list_files_missing = true
setup()
mock.first_update()
check(not xms_nq.is_ready(), "runtime disabled without xms.list_files")
check(mock.log_count("quest runtime disabled") == 1, "exactly one disabled line")
mock.list_files_missing = false

-- ============================================================================ (h) unit checks
section("(h) unit: cp1251, fnv1a, serializer, format_text")
setup()
local util = xms_nq_util
local s, lost = util.to_cp1251("Привет — «мир» Ё ё № … €")
check(#s == 24 and lost == 0, "cyrillic and typography map to cp1251 (" .. #s .. " bytes, " .. lost .. " lost)")
check(string.byte(s, 1) == 0xCF and string.byte(s, 8) == 0x97 and string.byte(s, 16) == 0xA8 and string.byte(s, 18) == 0xB8 and string.byte(s, 20) == 0xB9 and string.byte(s, 22) == 0x85 and string.byte(s, 24) == 0x88, "cp1251 byte values")
local s2, lost2 = util.to_cp1251("ok ☃")
check(s2 == "ok ?" and lost2 == 1, "unknown char -> ? and counted")
check(util.fnv1a("") == 2166136261, "fnv1a empty")
check(util.fnv1a("a") == 0xE40C292C, "fnv1a 'a'")
check(util.fnv1a("foobar") == 0xBF9CF968, "fnv1a 'foobar'")
local t = { a = 1, b = "x\ny", c = { true, false, 2.5 }, ["k k"] = { z = "q" } }
local rt = util.deserialize(util.serialize(t))
check(rt.a == 1 and rt.b == "x\ny" and rt.c[3] == 2.5 and rt["k k"].z == "q", "serialize/deserialize round trip")
check(util.decode(util.encode(t)).c[1] == true, "encode/decode (marshal path)")
local ctx = { qs = { vars = { name = "Wolf", n = 3 } } }
check(util.format_text(ctx, "hi {var:name} x{var:n} {actor}") == "hi Wolf x3 Strelok", "placeholders substituted")
-- A variable keeps the asset's raw UTF-8 so that nq.var comparisons stay byte-equal,
-- but the text it is spliced into is already cp1251 - splicing without converting
-- put UTF-8 in the middle of a cp1251 string and the PDA showed question marks.
ctx.qs.vars.who = "Волк"
check(util.format_text(ctx, "{var:who}") == util.to_cp1251("Волк"), "a non-ASCII variable is converted on splice")
check(util.format_text(ctx, "x{var:n}") == "x3", "a number variable is untouched")
check(util.format_text(ctx, "{var:missing}") == "", "an unknown variable is still empty")
local g0 = util.game_secs()
check(g0 == 1325376000, "game secs are absolute civil seconds (2012-01-01 = " .. g0 .. ")")
mock.advance_game(90061)
check(util.game_secs() - g0 == 90061, "game secs advance with CTime fields (" .. (util.game_secs() - g0) .. ")")

-- ============================================================================ (i) validation codes
section("(i) validation codes on inline assets")
setup()
mock.first_update()
local loader = xms_nq_load
local function codes_of(src)
	local q = loader.load_asset("mod_x", "inline.nqasset", src)
	local set = {}
	for _, p in ipairs(q.problems) do set[p.code] = (set[p.code] or 0) + 1 end
	return set, q
end
local c
c = codes_of([[return { nq = 1, id = "x", nodes = { { id = "s", kind = "trigger.start", out = { next = "e" } }, { id = "e", kind = "flow.end" } } }, nil, true]])
check(c.E003 == 1, "E003 multiple return values after a nil")
local _, shorthand = codes_of([[return { nq = 1, id = "x", vars = { x = 0 }, nodes = {
	{ id = "s", kind = "trigger.start", cond = { kind = "var", params = { name = "x", value = 0 } }, on_enter = { kind = "var.set", params = { name = "x", value = 1 } }, out = { next = "e" } },
	{ id = "e", kind = "flow.end" },
} }]])
local short_start = shorthand.node_by_id.s
check(shorthand.valid and #short_start.cond == 1 and #short_start.on_enter == 1, "single condition/action shorthand is preserved")
local _, sparse = codes_of([[return { nq = 1, id = "x", vars = { x = 0 }, nodes = {
	[2] = { id = "s", kind = "trigger.start", on_enter = { [3] = { kind = "var.set", params = { name = "x", value = 1 } } }, out = { next = "e" } },
	[7] = { id = "e", kind = "flow.end" },
} }]])
check(sparse.valid and sparse.node_by_id.s and #sparse.node_by_id.s.on_enter == 1, "sparse literal lists match editor canonicalization")
c = codes_of([[return { id = "x", nodes = { { id = "s", kind = "trigger.start" } } }]])
check(c.E001 == 1, "E001 nq missing")
c = codes_of([[return { nq = 1, id = "Bad-Id", nodes = { { id = "s", kind = "trigger.start" } } }]])
check(c.E002 == 1, "E002 quest id pattern")
c = codes_of([[return { nq = 1, id = "x", nodes = { { id = "s", kind = "trigger.start" }, { id = "s", kind = "flow.step" }, { id = "Bad", kind = "flow.step" } } }]])
check(c.E004 == 2, "E004 duplicate / bad node id (" .. tostring(c.E004) .. ")")
c = codes_of([[return { nq = 1, id = "x", nodes = { { id = "s", kind = "trigger.start", out = { next = "a" } }, { id = "a", kind = "no.such", }, { id = "b", kind = "item.give" }, { id = "c", kind = "flow.step", on_enter = { { kind = "var" } }, cond = { { kind = "item.give" } } } } }]])
check(c.E005 == 4, "E005 unknown kind / wrong position x4 (" .. tostring(c.E005) .. ")")
c = codes_of([[return { nq = 1, id = "x", nodes = { { id = "s", kind = "trigger.start", out = { next = "a" } }, { id = "a", kind = "objective.fetch", params = { count = 0 } }, { id = "b", kind = "flow.step", on_enter = { { kind = "item.give", params = { section = 5 } }, { kind = "news.tip", params = { text = "ok", duration = "x" } } } }, { id = "c", kind = "wait.timer" } } }]])
check(c.E006 == 4, "E006 required/type/min x4 (" .. tostring(c.E006) .. ")")
check(c.E022 == 1, "E022 objective.fetch with neither section nor item (" .. tostring(c.E022) .. ")")
c = codes_of([[return { nq = 1, id = "x", nodes = { { id = "a", kind = "flow.step" } } }]])
check(c.E008 == 1 and c.W020 == 1, "E008 no trigger, W020 unreachable")
c = codes_of([[return { nq = 1, id = "x", nodes = { { id = "s", kind = "trigger.start", out = { next = "j" } }, { id = "j", kind = "flow.join" }, { id = "z", kind = "flow.join" } } }]])
check(c.E009 == 1 and c.W021 == 2 and c.W020 == 1, "E009 join without inputs, W021 waiting nodes without outputs")
local duplicate_codes, duplicate_edges = codes_of([[return { nq = 1, id = "x", nodes = { { id = "s", kind = "trigger.start", out = { next = { "e", "e" } } }, { id = "e", kind = "flow.end" } } }]])
check(duplicate_codes.W022 == 1 and #duplicate_edges.node_by_id.s.out.next == 1, "W022 duplicate edge is reported and ignored")
c = codes_of([[return { nq = 1, id = "x", nodes = {
	{ id = "s", kind = "trigger.start", out = { next = "t" } },
	{ id = "t", kind = "dialog.topic", params = { npc = { story = "n" }, text = "hi" }, out = { next = "p1" } },
	{ id = "p1", kind = "dialog.actor_phrase", params = { text = "wrong side" }, out = { next = "p2" } },
	{ id = "p2", kind = "dialog.npc_phrase", params = { text = "x" }, cond = { { kind = "event.signal", params = { name = "s" } } } },
	{ id = "p3", kind = "dialog.npc_phrase", params = { text = "orphan" } },
	{ id = "w", kind = "flow.step", out = { next = "p3" } },
	{ id = "e", kind = "flow.end" },
} }]])
check(c.E010 == 3, "E010 alternation x2 + unreachable phrase (" .. tostring(c.E010) .. ")")
check(c.E011 == 1, "E011 phrase entered from the world")
check(c.E020 == 1, "E020 event cond in a phrase")
check(c.W011 == 1, "W011 non-leaf phrase without unconditional continuation")
c = codes_of([[return { nq = 1, id = "x", nodes = {
	{ id = "s", kind = "trigger.start", out = { next = "b" } },
	{ id = "b", kind = "flow.branch", params = { cases = { { name = "a", cond = { { kind = "event.item_taken" } } }, { name = "a", cond = {} } } }, out = { a = "r" } },
	{ id = "r", kind = "flow.random", params = { cases = { { name = "q", weight = 0 } } } },
	{ id = "w", kind = "wait.any", params = { cases = {} } },
	{ id = "e", kind = "flow.end" },
} }]])
check(c.E020 == 1, "E020 event in flow.branch cases")
check(c.E021 == 3, "E021 duplicate case, weight <= 0, empty cases (" .. tostring(c.E021) .. ")")
c = codes_of([[return { nq = 1, id = "x", vars = { a = 1 }, tasks = { t = { title = "t" } }, nodes = {
	{ id = "s", kind = "trigger.start", out = { next = "b" } },
	{ id = "b", kind = "flow.step", on_enter = {
		{ kind = "var.set", params = { name = "zz", value = 1 } },
		{ kind = "task.give", params = { task = "nope" } },
		{ kind = "map.spot", params = { target = { ref = "ghost" } } },
		{ kind = "lua", params = { code = "this is not lua" } },
	}, cond = { { kind = "node_done", params = { node = "missing" } } }, out = { next = "e" } },
	{ id = "e", kind = "flow.end" },
} }]])
check(c.E030 == 4, "E030 var/task/node/ref references (" .. tostring(c.E030) .. ")")
check(c.W030 == nil, "W030 is not the game's code for an uncreated ref any more")
check(c.E050 == 1, "E050 lua syntax error")
c = codes_of([[return { nq = 1, id = "x", nodes = {
	{ id = "s", kind = "trigger.start", out = { next = "b" } },
	{ id = "b", kind = "flow.step", on_enter = { { kind = "spawn.squad", params = { section = "sq", smart = "sm", hold = false } }, { kind = "news.tip", params = { text = "☃ snow" } } } },
} }]])
check(c.W031 == 1 and c.W040 == 1 and c.W070 == 1, "W031 hold=false, W040 char outside cp1251, W070 no flow.end")
local _, qq = codes_of([[return { nq = 1, id = "x", title = { eng = "Eng", rus = "Рус" }, nodes = { { id = "s", kind = "trigger.start", out = { next = "e" } }, { id = "e", kind = "flow.end", once = "yes" } } }]])
check(qq.title == mock.cp("Рус") and qq.errors == 1, "language pick rus + E006 once type")
mock.languages = { "ger", "eng", "rus" }
check(xms_nq_util.pick_text({ eng = "Eng", rus = "Рус" }) == "Eng", "a text without the language in use is taken from the next one of its order")
check(xms_nq_util.pick_text({ pol = "Pol" }) == "Pol", "a text in none of them is taken as it is")
mock.languages = { "rus", "eng" }
c = codes_of([[return { nq = 1, id = "x", nodes = { { id = "s", kind = "trigger.start", out = { next = "t" } }, { id = "t", kind = "dialog.topic", params = { npc = { story = "n" }, text = "hi" }, once = false } } }]])
check(c.W012 == 1 and c.W013 == 1, "W012 topic without phrases, W013 topic once=false without conds")

-- ============================================================================ (j) restart, repeat+cooldown, level_entered, quest.activate, random, real timer
section("(j) flow.end restart, trigger.when repeat/cooldown, level_entered, quest.activate, flow.random, wait.timer real")
setup()
mock.overrides["mod_a/loop.nqasset"] = [[return { nq = 1, id = "loop", vars = { n = 0 }, nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "tick" } },
	{ id = "tick", kind = "flow.step", on_enter = { { kind = "var.add", params = { name = "n", delta = 1 } } }, out = { next = "w" } },
	{ id = "w", kind = "wait.when", params = { timeout = { seconds = 1 } }, cond = { { kind = "has_info", params = { info = "never" } } }, out = { done = "fin", timeout = "br" } },
	{ id = "br", kind = "flow.branch", params = { cases = { { name = "again", cond = { { kind = "has_info", params = { info = "stop" }, ["not"] = true } } } } }, out = { again = "fin_restart", ["else"] = "fin" } },
	{ id = "fin_restart", kind = "flow.end", params = { status = "completed", restart = true } },
	{ id = "fin", kind = "flow.end", params = { status = "failed" } },
} }]]
mock.overrides["mod_a/rep.nqasset"] = [[return { nq = 1, id = "rep", vars = { hits = 0 }, nodes = {
	{ id = "t", kind = "trigger.when", params = { ["repeat"] = true, cooldown = { seconds = 1 } }, cond = { { kind = "has_item", params = { section = "bread" } } }, out = { next = "hit" } },
	{ id = "hit", kind = "flow.step", on_enter = { { kind = "var.add", params = { name = "hits", delta = 1 } } } },
} }]]
mock.overrides["mod_a/misc.nqasset"] = [[return { nq = 1, id = "misc", vars = { entered = false, pick = "" }, nodes = {
	{ id = "lvl", kind = "trigger.when", cond = { { kind = "event.level_entered", params = { level = "l01_escape" } } }, out = { next = "mark" } },
	{ id = "mark", kind = "flow.step", on_enter = { { kind = "var.set", params = { name = "entered", value = true } }, { kind = "quest.activate", params = { quest = "manual2" } } }, out = { next = "rnd" } },
	{ id = "rnd", kind = "flow.random", params = { cases = { { name = "a", weight = 1 }, { name = "b", weight = 1 } } }, out = { a = "pa", b = "pb" } },
	{ id = "pa", kind = "flow.step", on_enter = { { kind = "var.set", params = { name = "pick", value = "a" } } }, out = { next = "tm" } },
	{ id = "pb", kind = "flow.step", on_enter = { { kind = "var.set", params = { name = "pick", value = "b" } } }, out = { next = "tm" } },
	{ id = "tm", kind = "wait.timer", params = { duration = { seconds = 2 } }, out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.overrides["mod_a/manual2.nqasset"] = [[return { nq = 1, id = "manual2", activation = "manual", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "s" } },
	{ id = "s", kind = "flow.step", on_enter = { { kind = "info.give", params = { info = "m2_done" } }, { kind = "sound.play", params = { theme = "pda_tips" } } }, out = { next = "e" } },
	{ id = "e", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
local UL, UR, UM, UM2 = "mod_a.loop", "mod_a.rep", "mod_a.misc", "mod_a.manual2"
-- misc (checked first: its real timer is short)
qs = core.quest_state(UM)
check(qs.vars.entered == true, "level_entered fired on first run")
check(qs.vars.pick == "a" or qs.vars.pick == "b", "flow.random picked a case (" .. tostring(qs.vars.pick) .. ")")
check(core.quest_status(UM2) == "completed" and has_alife_info("m2_done"), "quest.activate ran the manual quest to completion")
check(mock.sounds[1] == "pda_tips", "sound.play reached xr_sound")
check(qs.tokens.tm ~= nil, "wait.timer real waiting")
qs = core.quest_state(UL)
check(qs and qs.vars.n == 1 and qs.tokens.w ~= nil, "loop: first pass waits with n=1")
mock.ticks(6)	-- 1.56 s real
qs = core.quest_state(UL)
check(qs.status == "active" and qs.vars.n == 1 and qs.tokens.w ~= nil, "loop: restart reset vars and re-armed trigger.start (n=" .. tostring(qs.vars.n) .. ")")
check(mock.log_has("mod_a.loop: completed %(restart%)"), "restart logged")
db.actor:give_info_portion("stop")
mock.ticks(6)
qs = core.quest_state(UL)
check(qs.status == "failed", "loop: else branch -> flow.end failed (" .. tostring(qs.status) .. ")")
-- repeat + cooldown
qs = core.quest_state(UR)
check(qs.status == "active" and qs.vars.hits == 0, "rep: armed, no bread")
local bread = mock.add_item("bread")
mock.ticks(1)
qs = core.quest_state(UR)
check(qs.vars.hits == 1, "rep: rising edge fired once")
mock.ticks(1)
check(core.quest_state(UR).vars.hits == 1, "rep: level stays true -> no refire")
mock.remove_item(bread)
mock.ticks(1)
bread = mock.add_item("bread")
mock.ticks(1)	-- 0.78 s after the fire: still inside the 1 s cooldown
check(core.quest_state(UR).vars.hits == 1, "rep: second edge inside cooldown waits")
mock.ticks(3)
check(core.quest_state(UR).vars.hits == 2, "rep: fires after the cooldown (hits=" .. core.quest_state(UR).vars.hits .. ")")
check(core.quest_state(UR).status == "active", "rep: repeat trigger keeps the quest active")
check(core.quest_status(UM) == "completed", "wait.timer real seconds elapsed -> misc completed")
if (failed > 0) then fail_dump() end

-- ============================================================================ (k) error policy
section("(k) error policy: action errors skip, cond errors read false, begin errors retry after 5 s, cancel on flow.end")
setup()
mock.overrides["mod_a/errs.nqasset"] = [[return { nq = 1, id = "errs", vars = { after = false, branch = "" }, nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "s" } },
	{ id = "s", kind = "flow.step", on_enter = {
		{ kind = "lua", params = { code = "error('action boom')" } },
		{ kind = "var.set", params = { name = "after", value = true } },
	}, out = { next = "b" } },
	{ id = "b", kind = "flow.branch", params = { cases = { { name = "bad", cond = { { kind = "lua", params = { code = "return nil + 1" } } } } } },
	  out = { bad = "pbad", ["else"] = "pelse" } },
	-- pbad is the branch NOT taken: it declares the ref (so the graph validates) and never runs,
	-- which is exactly the "used before its creator on this path" case the retry exists for
	{ id = "pbad", kind = "flow.step", on_enter = {
		{ kind = "var.set", params = { name = "branch", value = "bad" } },
		{ kind = "spawn.object", params = { section = "ghost_npc", place = { level = "l01_escape", pos = { 0, 0, 0 } }, ref = "ghost" } },
	} },
	{ id = "pelse", kind = "flow.step", on_enter = { { kind = "var.set", params = { name = "branch", value = "else" } } }, out = { next = "kill" } },
	{ id = "kill", kind = "objective.kill", params = { target = { ref = "ghost" } }, out = { done = "e" } },
	{ id = "e", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
local UE = "mod_a.errs"
qs = core.quest_state(UE)
check(qs.vars.after == true, "action error skipped, following action ran")
check(mock.log_has("errs/s: enter#0 lua: .*action boom"), "action error logged with slot and kind")
check(qs.vars.branch == "else", "cond error reads as false -> else branch")
check(qs.tokens.kill ~= nil and qs.tokens.kill.b == nil, "begin error (ref not created yet) keeps the token, not begun")
check(qs.errors.kill ~= nil and string.find(qs.errors.kill, "ref 'ghost' is not created yet", 1, true) ~= nil, "errors[node] recorded")
mock.ticks(4)	-- ~1 s: no retry yet
qs = core.quest_state(UE)
check(qs.tokens.kill.b == nil, "no retry inside 5 s")
local ghost = mock.add_npc("ghost_npc", nil, { name = "Ghost" })
core.ref_set(qs, "ghost", { id = ghost:id(), kind = "npc", section = "ghost_npc" })
mock.ticks(20)	-- > 5 s
qs = core.quest_state(UE)
check(qs.tokens.kill.b == true and qs.errors.kill == nil, "begin retried after 5 s and succeeded once the ref exists")
core.finish_quest(UE, "failed", false)
check(next(core.quest_state(UE).tokens) == nil and core.quest_status(UE) == "failed", "flow.end path cancels waiting tokens")
if (failed > 0) then fail_dump() end

-- ============================================================================ (l) dialog_branching
section("(l) dialog_branching: dialogs_for, phrase graph, talk -> accept -> kill -> report -> reward -> end")
setup()
mock.first_update()
core = xms_nq
local dlg = xms_nq_dialog
qs = core.quest_state(UID_C)
check(qs and qs.tokens.meet ~= nil and qs.tokens.meet.b == true, "meet topic waits")
-- topic list for Wolf and for a stranger
local other_npc = mock.add_npc("stranger", "esc_stranger", { community = "bandit", name = "Stranger" })
local ids = xms.dialogs_for(wolf, db.actor)
check(#ids == 1 and ids[1] == D_MEET, "dialogs_for(wolf) lists the meet topic only (" .. table.concat(ids, ",") .. ")")
check(#xms.dialogs_for(other_npc, db.actor) == 0, "dialogs_for(stranger) is empty")
check(mock.log_has("dialogs: 2 topic%(s%) registered"), "both topic dialogs registered")
-- the recorded graph
local g = mock.dialog_load(D_MEET)
check(g.phrases["0"] and g.phrases["0"].text == mock.cp("Слышал, у тебя проблемы с кабанами.") and g.phrases["0"].gw == -10000, "root '0' = topic text (cp1251)")
check(g.phrases["0"].script.text == nil and #g.phrases["0"].script.pre == 0 and has(g.phrases["0"].script.act, "xms_nq_dialog.act"), "root: static text, no precondition, action attached")
check(g.edges["0"] and #g.edges["0"] == 1 and g.edges["0"][1] == "wolf_1", "root -> wolf_1")
check(g.phrases.wolf_1.gw == -10000 and g.phrases.wolf_1.text == mock.cp("Лезут из леса каждую ночь. Перебьёшь их — не обижу."), "wolf_1 goodwill -10000, cp1251 text")
check(#g.phrases.wolf_1.script.pre == 0, "unconditional phrase: no precondition attached (structure = availability)")
local kids = g.edges.wolf_1 or {}
check(#kids == 3 and kids[1] == "accept" and kids[2] == "ask_more" and kids[3] == "decline", "wolf_1 -> accept, ask_more, decline in declared order")
check(g.phrases.accept.gw == -10000 and g.phrases.ask_more.gw == -10001 and g.phrases.decline.gw == -10002, "children goodwill -10000 - index")
check(#g.phrases.wolf_rich.script.pre == 1 and g.phrases.wolf_rich.script.pre[1] == "xms_nq_dialog.pre", "conditional phrase has the precondition")
check(#g.phrases.wolf_poor.script.pre == 0, "wolf_poor unconditional")
check(g.edges.ask_more and g.edges.ask_more[1] == "wolf_rich" and g.edges.ask_more[2] == "wolf_poor"
	and g.edges.ask_more[3] == "nq_auto_ask_more" and g.phrases["nq_auto_ask_more"] ~= nil,
	"wolf_rich (cond) + wolf_poor (uncond): the group still gets the hidden fallback leaf")
check(#g.phrases["nq_auto_ask_more"].script.pre == 0 and g.phrases["nq_auto_ask_more"].gw < g.phrases.wolf_poor.gw,
	"the fallback leaf is unconditional and ranks last")
check(g.edges.back and g.edges.back[1] == "wolf_1" and g.phrases.wolf_1.ord < g.phrases.back.ord, "back -> wolf_1 (edge to an existing phrase, nil return handled)")
local nauto = 0
for id in pairs(g.phrases) do if (string.find(id, "^nq_auto_")) then nauto = nauto + 1 end end
check(nauto == 1, "one automatic reply in the reference quest (the ask_more group has a conditional child)")
check(mock.dialog_loads == 1, "graph built once")
-- talk 1: ask twice (rich, then poor after spending), loop back, accept
mock.talk_open(wolf)
local topics = mock.talk_topics()
check(#topics == 1 and topics[1] == D_MEET, "topic mode lists meet")
mock.talk_start(D_MEET)
check(mock.talk.log[1].who == "actor" and mock.talk.log[1].id == "0", "actor says the topic")
check(mock.talk.log[2].who == "npc" and mock.talk.log[2].id == "wolf_1", "NPC answers wolf_1")
local opts = mock.talk_options()
check(#opts == 3 and opts[1] == "accept" and opts[2] == "ask_more" and opts[3] == "decline", "actor options in declared order (" .. table.concat(opts, ",") .. ")")
mock.talk_say("ask_more")
check(mock.talk.log[#mock.talk.log].id == "wolf_rich", "has_money 1000 -> wolf_rich picked first")
check(core.quest_state(UID_C).vars.asked == 1, "ask_more on_exit: asked = 1")
opts = mock.talk_options()
check(#opts == 1 and opts[1] == "back", "only 'back' after wolf_rich")
mock.talk_say("back")
check(mock.talk.log[#mock.talk.log].id == "wolf_1", "back -> wolf_1 again (cycle)")
db.actor._money = 500
mock.talk_say("ask_more")
check(mock.talk.log[#mock.talk.log].id == "wolf_poor", "500 RU -> wolf_rich filtered, wolf_poor said")
check(core.quest_state(UID_C).vars.asked == 2, "asked = 2")
mock.talk_say("back")
mock.talk_say("accept")
qs = core.quest_state(UID_C)
check(qs.vars.agreed == true, "accept on_exit: agreed = true")
check(qs.tasks.kill_boars == "active" and mock.task_by_id("nq." .. UID_C .. ".kill_boars") ~= nil, "accept on_exit: task kill_boars given")
check(mock.talk.current == nil, "accept is a leaf: dialog finished")
check(qs.tokens.meet ~= nil and qs.tokens.kill == nil, "nothing moved yet: transitions wait for the queue")
check(#mock.talk_topics() == 0, "topic pending completion is already hidden from the list")
mock.tick(50)
qs = core.quest_state(UID_C)
check(qs.tokens.meet == nil and qs.done.meet == "dialog.topic", "next frame: meet completed (once -> done)")
check(qs.tokens.kill ~= nil and qs.tokens.kill.b == true, "kill entered from the world exit of accept")
local sq = qs.refs.boars and mock.se[qs.refs.boars.id]
check(sq ~= nil and sq._section == "simulation_boar" and sq.smart_id == mock.smarts["esc_smart_terrain_3_16"].id, "squad spawned at esc_smart_terrain_3_16, ref boars")
check(sq.scripted_target == "esc_smart_terrain_3_16" and qs.refs.boars.hold == true, "hold: scripted_target = smart")
check(mock.sor:get("nq." .. UID_C .. ".boars") == sq.id, "ref story id registered")
check(#mock.talk_topics() == 0, "meet gone from dialogs_for (once)")
mock.talk_close()
-- (n) save -> new Lua state -> load in the middle: dialogs re-registered, hold re-applied, task kept
section("(n) save/rebuild/load mid quest: dialogs re-registered, hold re-applied, tasks kept")
mock.tick(50)
sq.scripted_target = nil
mock.dialogs_registered = {}		-- pretend the process forgot (it does not, but re-registration must be idempotent)
mock.reload()
mock.first_update()
core = xms_nq
qs = core.quest_state(UID_C)
check(qs and qs.tokens.kill ~= nil and qs.tokens.kill.b == true and qs.tokens.kill.w.id == sq.id, "kill token restored with its squad id")
check(mock.dialogs_registered[D_MEET] ~= nil and mock.dialogs_registered[D_REPORT] ~= nil, "topic dialogs registered again")
check((mock.dialog_invalidated[D_MEET] or 0) >= 1 and mock.dialog_shared[D_MEET] == nil, "cached graph invalidated on init")
check(sq.scripted_target == "esc_smart_terrain_3_16", "hold re-applied on init")
sq.scripted_target = nil
SendScriptCallback("squad_on_register", sq)
check(sq.scripted_target == "esc_smart_terrain_3_16", "hold re-applied on squad_on_register")
check(mock.task_by_id("nq." .. UID_C .. ".kill_boars") ~= nil and qs.tasks.kill_boars == "active", "task survives the load")
check(#xms.dialogs_for(wolf, db.actor) == 0, "no topic offered while the hunt runs")
-- kill the boars online: squad_npc_death events, last member -> squad_dead
local members = {}
for k in sq:squad_members() do members[#members + 1] = k.id end
check(#members == 2, "two boars")
mock.kill_member(sq, members[1], db.actor)
mock.ticks(1)
qs = core.quest_state(UID_C)
check(qs.tokens.kill ~= nil and qs.tokens.kill.w.hit == true, "one boar down: still waiting, actor kill noted")
mock.kill_member(sq, members[2], db.actor)
mock.ticks(2)
qs = core.quest_state(UID_C)
check(qs.tokens.kill == nil and qs.tokens.report ~= nil, "squad dead -> kill done -> report topic waits")
check(mock.se[sq.id] == nil, "squad object gone")
-- talk 2: report -> reward -> end
mock.talk_open(wolf)
topics = mock.talk_topics()
check(#topics == 1 and topics[1] == D_REPORT, "report topic offered")
local money0 = db.actor:money()
mock.talk_start(D_REPORT)
check(mock.talk.log[#mock.talk.log].id == "wolf_thanks" and mock.talk.current == nil, "NPC says wolf_thanks (leaf), dialog finished")
check(mock.count_items("wpn_pm") == 1 and mock.relocated("in", "wpn_pm") == 1, "item.give through the dialog transfer")
check(db.actor:money() == money0 + 1500, "money.give +1500 in dialog")
check(core.quest_state(UID_C).tasks.kill_boars == "completed" and task_news_count("complete", "nq." .. UID_C .. ".kill_boars") == 1, "dialog task.complete emits one completion notification")
mock.talk_close()
mock.ticks(2)
qs = core.quest_state(UID_C)
check(qs.status == "completed" and next(qs.tokens) == nil, "report done -> finish -> quest completed")
check(#xms.dialogs_for(wolf, db.actor) == 0, "no topics left")
if (failed > 0) then fail_dump() end

-- ============================================================================ (l2) automatic reply + placeholders
section("(l2) automatic reply where every child is conditional; placeholders: static root, dynamic phrases")
setup()
mock.overrides["mod_a/auto.nqasset"] = [[return { nq = 1, id = "auto", vars = { x = 0 }, nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "t" } },
	{ id = "t", kind = "dialog.topic", params = { npc = { story = "esc_2_12_stalker_wolf" }, text = "Тема {var:x}." }, out = { next = "n1" } },
	{ id = "n1", kind = "dialog.npc_phrase", params = { text = "Реплика {var:x}" }, out = { next = { "a_rich", "a_x" } } },
	{ id = "a_rich", kind = "dialog.actor_phrase", params = { text = "rich" }, cond = { { kind = "has_money", params = { amount = 5000 } } }, out = { next = "n_end" } },
	{ id = "a_x", kind = "dialog.actor_phrase", params = { text = "x" }, cond = { { kind = "var", params = { name = "x", op = "eq", value = 1 } } }, out = { next = "n_end" } },
	{ id = "n_end", kind = "dialog.npc_phrase", params = { text = "конец" }, out = { next = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
local UAUTO, D_T = "mod_a.auto", "nq.mod_a.auto.t"
check(core.quest_def(UAUTO) ~= nil and core.quest_def(UAUTO).warnings >= 1, "W011 reported at load")
mock.talk_open(wolf)
check(has(mock.talk_topics(), D_T), "topic offered")
g = mock.dialog_load(D_T)
check(g.phrases["0"].text == mock.cp("Тема 0.") and g.phrases["0"].script.text == nil, "root text formatted statically at build (x=0)")
check(g.phrases.n1.script.text == "xms_nq_dialog.text", "phrase with a placeholder uses SetScriptText")
check(g.phrases["nq_auto_n1"] ~= nil and g.phrases["nq_auto_n1"].text == "st_nq_goodbye" and g.phrases["nq_auto_n1"].gw == -10002, "automatic actor reply added last")
check(#g.phrases["nq_auto_n1"].script.pre == 0 and #g.phrases["nq_auto_n1"].script.act == 0, "automatic reply: no scripts")
check(g.edges["nq_auto_n1"] == nil, "automatic reply is a leaf")
mock.talk_start(D_T)
check(mock.talk.log[2].id == "n1" and mock.talk.log[2].text == mock.cp("Реплика 0"), "dynamic phrase text formatted on show")
opts = mock.talk_options()
check(#opts == 1 and opts[1] == "nq_auto_n1", "no money, x=0: only the automatic reply survives (assert guard)")
mock.talk_say("nq_auto_n1")
check(mock.talk.current == nil, "automatic reply closes the dialog")
mock.tick(50)
check(core.quest_state(UAUTO).tokens.t ~= nil and has(mock.talk_topics(), D_T), "automatic reply does not pass the topic: still offered")
core.set_var(UAUTO, "x", 1)
mock.talk_start(D_T)
check(mock.talk.log[#mock.talk.log].text == mock.cp("Реплика 1"), "phrase text follows the var")
opts = mock.talk_options()
check(#opts == 2 and opts[1] == "a_x" and opts[2] == "nq_auto_n1", "a_x now available, automatic reply still last")
mock.talk_say("a_x")
check(mock.talk.log[#mock.talk.log].id == "n_end" and mock.talk.current == nil, "n_end leaf said")
mock.talk_close()
mock.ticks(2)
check(core.quest_status(UAUTO) == "completed", "leaf -> topic done -> fin")
-- root text is frozen until the graph is rebuilt: nq reload invalidates
check(mock.dialog_load(D_T).phrases["0"].text == mock.cp("Тема 0."), "root caption still the build-time text")
xms_nq_console.exec("reload")
check(mock.dialog_shared[D_T] == nil, "nq reload dropped the cached graph")
if (failed > 0) then fail_dump() end

-- ============================================================================ (m) initiator = npc
section("(m) initiator=npc: start dialog set while the topic waits, re-applied, restored at the end")
setup()
mock.overrides["mod_a/npc_init.nqasset"] = [[return { nq = 1, id = "npc_init", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "greet" } },
	{ id = "greet", kind = "dialog.topic", params = { npc = { story = "esc_2_12_stalker_wolf" }, text = "Эй, сталкер, подойди.", initiator = "npc" }, out = { next = "a1" } },
	{ id = "a1", kind = "dialog.actor_phrase", params = { text = "Чего тебе?" }, out = { next = "w1" } },
	{ id = "w1", kind = "dialog.npc_phrase", params = { text = "Ничего. Иди." }, out = { next = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
local UN, D_GREET = "mod_a.npc_init", "nq.mod_a.npc_init.greet"
check(core.quest_state(UN).tokens.greet ~= nil, "greet waits")
check(wolf:get_start_dialog() == nil, "start dialog not touched before the first poll")
mock.ticks(1)
check(wolf:get_start_dialog() == D_GREET, "poll set the start dialog on Wolf")
check(not has(xms.dialogs_for(wolf, db.actor), D_GREET), "npc-initiated topic is not in the actor's list")
wolf:set_start_dialog("hello_dialog")	-- xr_meet interferes
mock.ticks(1)
check(wolf:get_start_dialog() == D_GREET, "start dialog re-applied over xr_meet")
mock.talk_open(wolf)
check(mock.talk.opened[1] == D_GREET and mock.talk.log[1].who == "npc" and mock.talk.log[1].id == "0", "NPC opens with the topic text")
opts = mock.talk_options()
check(#opts == 1 and opts[1] == "a1", "actor answers a1")
mock.talk_say("a1")
check(mock.talk.log[#mock.talk.log].id == "w1" and mock.talk.current == nil, "NPC w1 (leaf) ends the dialog")
mock.talk_close()
mock.ticks(2)
check(core.quest_status(UN) == "completed", "quest completed")
check(wolf:get_start_dialog() == nil, "start dialog restored when the topic finished")
if (failed > 0) then fail_dump() end

-- ============================================================================ (o) nq reload
section("(o) nq reload invalidates and re-registers dialogs; refused mid-talk, retried on close")
setup()
mock.first_update()
core = xms_nq
mock.dialog_load(D_MEET)
check(mock.dialog_shared[D_MEET] ~= nil, "graph cached")
xms_nq_console.exec("reload")
check(mock.dialog_shared[D_MEET] == nil and (mock.dialog_invalidated[D_MEET] or 0) >= 2, "reload invalidated the cached graph")
check(mock.dialogs_registered[D_MEET] ~= nil and mock.dialogs_registered[D_REPORT] ~= nil, "dialogs still registered after reload")
mock.talk_open(wolf)
mock.talk_topics()
check(mock.dialog_shared[D_MEET] ~= nil, "graph rebuilt on the next talk")
xms_nq_console.exec("reload")
check(mock.dialog_shared[D_MEET] ~= nil and mock.log_has("could not be invalidated now"), "invalidate refused while talking, warning logged")
mock.talk_close()
check(mock.dialog_shared[D_MEET] == nil, "retried when the talk closed")
if (failed > 0) then fail_dump() end

-- ============================================================================ (p) tasks lost by the engine
section("(p) task recreated when the actor registry lost it")
setup()
mock.first_update()
core = xms_nq
check(mock.task_by_id(T_BREAD) ~= nil, "task given")
mock.tasks_lost()
check(mock.task_by_id(T_BREAD) == nil, "registry emptied")
mock.news = {}
mock.reload()
mock.first_update()
core = xms_nq
tb = mock.task_by_id(T_BREAD)
check(tb ~= nil and tb:get_state() == task.in_progress and tb:get_title() == mock.cp("Хлеб для новичков"), "task recreated from the declaration on init")
check(mock.log_has("task bring_bread was missing from the PDA, recreated"), "recreation logged")
check(task_news_count("new", T_BREAD) == 1, "recreated task emits one new-task notification")
check(core.quest_state(UID_A).tasks.bring_bread == "active", "status active")
-- task.give on an already active task only refreshes it, no second registry entry
local before_n = #db.actor._tasks
local before_new = task_news_count("new", T_BREAD)
core.run_actions(core.make_ctx(UID_A, "intro"), { { kind = "task.give", params = { task = "bring_bread" } } }, "enter")
check(#db.actor._tasks == before_n and task_news_count("new", T_BREAD) == before_new, "second task.give is idempotent")
-- task.remove: silent, status none
core.run_actions(core.make_ctx(UID_A, "intro"), { { kind = "task.remove", params = { task = "bring_bread" } } }, "enter")
check(core.quest_state(UID_A).tasks.bring_bread == nil and mock.task_by_id(T_BREAD):get_state() == task.fail and task_news_count("fail", T_BREAD) == 0, "task.remove closes silently, task_status none")
-- task.set_target / set_text on an active task
core.run_actions(core.make_ctx(UID_B, "hunt"), { { kind = "task.give", params = { task = "hunt" } } }, "enter")
local hunt_id = "nq." .. UID_B .. ".hunt"
local th = mock.task_by_id(hunt_id)
check(th ~= nil and th:get_map_object_id() == 65535, "hunt task without a target (ref boars not created yet)")
local before_update = task_news_count("updated", hunt_id)
core.run_actions(core.make_ctx(UID_B, "hunt"), { { kind = "task.set_target", params = { task = "hunt", target = { smart = "esc_smart_terrain_2_12" } } } }, "enter")
check(th:get_map_object_id() == mock.smarts["esc_smart_terrain_2_12"].id and th:get_map_location() == "secondary_task_location" and task_news_count("updated", hunt_id) == before_update + 1, "task.set_target -> map location and one updated news")
check(mock.spots[mock.smarts["esc_smart_terrain_2_12"].id .. "|ui_secondary_task_blink"] ~= nil, "blink spot added")
before_update = task_news_count("updated", hunt_id)
core.run_actions(core.make_ctx(UID_B, "hunt"), { { kind = "task.set_target", params = { task = "hunt", target = { smart = "esc_smart_terrain_2_12" } } } }, "enter")
check(task_news_count("updated", hunt_id) == before_update, "task.set_target suppresses a semantic no-op update")
-- hand-built action lists skip the loader, so the text is passed already converted (cp1251)
before_update = task_news_count("updated", hunt_id)
core.run_actions(core.make_ctx(UID_B, "hunt"), { { kind = "task.set_text", params = { task = "hunt", title = mock.cp("Новый заголовок"), descr = mock.cp("Новое описание") } } }, "enter")
check(th:get_title() == mock.cp("Новый заголовок") and th:get_description() == mock.cp("Новое описание") and task_news_count("updated", hunt_id) == before_update + 1, "task.set_text changes fields and emits one updated news")
before_update = task_news_count("updated", hunt_id)
core.run_actions(core.make_ctx(UID_B, "hunt"), { { kind = "task.set_text", params = { task = "hunt", title = mock.cp("Новый заголовок"), descr = mock.cp("Новое описание") } } }, "enter")
check(task_news_count("updated", hunt_id) == before_update, "task.set_text suppresses a semantic no-op update")
local hunt_def = core.quest_def(UID_B).tasks.hunt
local saved_target = hunt_def.target
hunt_def.target = { smart = "esc_smart_terrain_2_12" }
local smart_id = mock.smarts["esc_smart_terrain_2_12"].id
level.map_remove_object_spot(smart_id, "ui_secondary_task_blink")
local map_add = level.map_add_object_spot
local blink_adds = 0
level.map_add_object_spot = function(...)
	blink_adds = blink_adds + 1
	return map_add(...)
end
core.run_actions(core.make_ctx(UID_B, "hunt"), { { kind = "task.give", params = { task = "hunt" } } }, "enter")
core.run_actions(core.make_ctx(UID_B, "hunt"), { { kind = "task.give", params = { task = "hunt" } } }, "enter")
level.map_add_object_spot = map_add
hunt_def.target = saved_target
check(blink_adds == 1, "repeated task.give keeps one blink spot")
before_update = task_news_count("updated", hunt_id)
core.run_actions(core.make_ctx(UID_B, "hunt"), { { kind = "task.set_target", params = { task = "hunt" } } }, "enter")
check(th:get_map_object_id() == 65535 and task_news_count("updated", hunt_id) == before_update + 1, "task.set_target clear emits one updated news")
before_update = task_news_count("updated", hunt_id)
core.run_actions(core.make_ctx(UID_B, "hunt"), { { kind = "task.set_target", params = { task = "hunt" } } }, "enter")
check(th:get_map_object_id() == 65535 and task_news_count("updated", hunt_id) == before_update, "task.set_target suppresses a repeated clear update")
core.run_actions(core.make_ctx(UID_B, "hunt"), { { kind = "task.fail", params = { task = "hunt" } } }, "enter")
check(th:get_state() == task.fail and core.quest_state(UID_B).tasks.hunt == "failed" and task_news_count("fail", hunt_id) == 1, "task.fail emits one failure notification")
-- undeclared task -> error logged, nothing else breaks
core.run_actions(core.make_ctx(UID_B, "hunt"), { { kind = "task.give", params = { task = "nope" } } }, "enter")
check(mock.log_has("task 'nope' is not declared"), "undeclared task errors at runtime")
if (failed > 0) then fail_dump() end

-- ============================================================================ (p2) reset/orphan task cleanup
section("(p2) reset and orphan cleanup close tasks without failure notifications")
setup()
mock.first_update()
core = xms_nq
tb = mock.task_by_id(T_BREAD)
core.reset(UID_A)
check(tb:get_state() == task.fail and task_news_count("fail", T_BREAD) == 0, "quest reset closes its task silently")

setup()
mock.first_update()
mock.ticks(1)
mock.news = {}
mock.deleted["mod_a/linear_fetch.nqasset"] = true
mock.reload()
mock.first_update()
tb = mock.task_by_id(T_BREAD)
check(tb:get_state() == task.fail and task_news_count("fail", T_BREAD) == 0, "orphan cleanup closes its task silently")
check(mock.log_has("quest is no longer installed, its PDA task bring_bread was closed"), "orphan cleanup logged")
if (failed > 0) then fail_dump() end

-- ============================================================================ (q) errors never propagate
section("(q) precondition/action errors are contained; the assert guard holds even when the quest ends mid-talk")
setup()
mock.overrides["mod_a/errd.nqasset"] = [[return { nq = 1, id = "errd", vars = { x = 0 }, nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "t" } },
	{ id = "t", kind = "dialog.topic", params = { npc = { story = "esc_2_12_stalker_wolf" }, text = "Проверка." }, out = { next = "n1" } },
	{ id = "n1", kind = "dialog.npc_phrase", params = { text = "n1" }, on_exit = { { kind = "lua", params = { code = "error('act boom')" } } }, out = { next = { "a_bad", "a_ok" } } },
	{ id = "a_bad", kind = "dialog.actor_phrase", params = { text = "bad" }, cond = { { kind = "lua", params = { code = "error('pre boom')" } } }, out = { next = "n2" } },
	{ id = "a_ok", kind = "dialog.actor_phrase", params = { text = "ok" }, out = { next = "n2" } },
	{ id = "n2", kind = "dialog.npc_phrase", params = { text = "n2" }, out = { next = "a_end" } },
	{ id = "a_end", kind = "dialog.actor_phrase", params = { text = "end" } },
} }]]
mock.first_update()
core = xms_nq
local UERR, D_ERR = "mod_a.errd", "nq.mod_a.errd.t"
mock.talk_open(wolf)
mock.talk_start(D_ERR)
check(mock.log_has("errd/n1: exit#0 lua: .*act boom"), "phrase on_exit error logged, talk goes on")
check(mock.log_has("errd/a_bad: cond lua: .*pre boom"), "precondition error logged")
opts = mock.talk_options()
check(#opts >= 1 and opts[1] == "a_ok", "erroring precondition reads false, unconditional phrase stays")
check(#opts == 2 and string.find(opts[2], "^nq_auto_"), "the group with a filtered phrase keeps its fallback leaf")
-- the quest ends while the window is open: unconditional phrases still pass, actions are ignored
core.finish_quest(UERR, "failed", false)
mock.talk_say("a_ok")
check(mock.talk.log[#mock.talk.log].id == "n2", "n2 (unconditional) offered and said although the quest is failed")
opts = mock.talk_options()
check(#opts == 1 and opts[1] == "a_end", "a_end still available")
mock.talk_say("a_end")
check(mock.talk.current == nil and core.quest_status(UERR) == "failed", "leaf said, quest untouched")
mock.talk_close()
-- entry points tolerate garbage
check(xms_nq_dialog.pre(nil, nil, "no.such.dialog", "0", "x") == true, "pre for an unknown dialog does not filter")
check(xms_nq_dialog.pre(nil, nil, D_ERR, "n1", "nq_auto_n1") == true, "pre for an automatic reply is true")
check(xms_nq_dialog.pre(nil, nil, D_ERR, "n1", "a_bad") == false, "pre for a conditional phrase of a finished quest is false")
xms_nq_dialog.act(nil, nil, "no.such.dialog", "0")
xms_nq_dialog.act(nil, nil, D_ERR, "a_ok")
check(xms_nq_dialog.text(nil, nil, "no.such.dialog", "p") == "p" and xms_nq_dialog.text(nil, nil, D_ERR, "n1") == "n1", "text falls back to the phrase id / static text without speakers")
check(type(xms.dialogs_for(nil, nil)) == "table", "dialogs_for(nil) returns a table")
-- world kinds through run_actions
section("(q2) world extras: spawn.squad/squad.move/squad.remove, spawn.object, npc.kill/remove, relations")
local ctxw = core.make_ctx(UID_B, "hunt")
qs = core.quest_state(UID_B)
core.run_actions(ctxw, { { kind = "spawn.squad", params = { section = "simulation_boar", smart = "esc_smart_terrain_2_12", ref = "guards", hold = true } } }, "enter")
local guards = qs.refs.guards and mock.se[qs.refs.guards.id]
check(guards ~= nil and guards.scripted_target == "esc_smart_terrain_2_12", "spawn.squad with hold")
core.run_actions(ctxw, { { kind = "squad.move", params = { target = { ref = "guards" }, smart = "esc_smart_terrain_3_16" } } }, "enter")
check(guards.scripted_target == "esc_smart_terrain_3_16" and qs.refs.guards.scripted == "esc_smart_terrain_3_16", "squad.move -> scripted_target and ref record")
core.run_actions(ctxw, { { kind = "squad.move", params = { target = { ref = "guards" }, follow_actor = true } } }, "enter")
check(guards.scripted_target == "actor", "squad.move follow_actor")
core.run_actions(ctxw, { { kind = "relation.set", params = { who = { ref = "guards" }, value = "enemy" } } }, "enter")
check(mock.squad_relations[guards.id] == "enemy", "relation.set on a squad ref")
core.run_actions(ctxw, { { kind = "squad.remove", params = { target = { ref = "guards" } } } }, "enter")
check(mock.se[guards.id] == nil, "squad.remove released the squad")
core.run_actions(ctxw, { { kind = "spawn.object", params = { section = "medkit", place = { level = "l01_escape", pos = { 1, 2, 3 } }, ref = "box" } } }, "enter")
check(qs.refs.box and mock.se[qs.refs.box.id] and mock.se[qs.refs.box.id]._section == "medkit", "spawn.object created + ref")
local victim = mock.add_npc("victim_npc", "victim_sid", { community = "bandit" })
core.run_actions(ctxw, { { kind = "relation.set", params = { who = { story = "victim_sid" }, value = "friend" } } }, "enter")
check(victim._goodwill == 1000, "relation.set friend -> force_set_goodwill 1000")
core.run_actions(ctxw, { { kind = "relation.goodwill", params = { who = { story = "victim_sid" }, delta = -300 } } }, "enter")
check(victim._goodwill == 700, "relation.goodwill delta on the NPC")
core.run_actions(ctxw, { { kind = "relation.set", params = { who = { community = "bandit" }, value = "enemy" } } }, "enter")
check(mock.faction_relations["bandit>stalker"] == -5000, "relation.set community -> set_factions_community")
core.run_actions(ctxw, { { kind = "relation.goodwill", params = { who = { community = "bandit" }, delta = 50 } } }, "enter")
check(mock.faction_goodwill.bandit == 50, "relation.goodwill community -> change_factions_community_num")
core.run_actions(ctxw, { { kind = "npc.kill", params = { npc = { story = "victim_sid" } } } }, "enter")
check(victim:alive() == false, "npc.kill online")
core.run_actions(ctxw, { { kind = "npc.remove", params = { npc = { story = "victim_sid" } } } }, "enter")
check(mock.se[victim:id()] == nil, "npc.remove released the server object")
-- objective.kill on a story NPC killed by the actor, by_actor honoured
mock.overrides["mod_a/kills.nqasset"] = [[return { nq = 1, id = "kills", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "k" } },
	{ id = "k", kind = "objective.kill", params = { target = { story = "boss_sid" }, by_actor = true }, out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
local boss = mock.add_npc("boss_npc", "boss_sid", { community = "bandit" })
xms_nq_console.exec("reload")
core = xms_nq
local UK = "mod_a.kills"
qs = core.quest_state(UK)
check(qs and qs.tokens.k ~= nil and qs.tokens.k.w.id == boss:id() and qs.tokens.k.w.kind == "npc", "kill waits on the story NPC")
boss:kill(other_npc or wolf)
mock.ticks(2)
qs = core.quest_state(UK)
check(qs.tokens.k ~= nil, "killed by somebody else: by_actor keeps waiting")
local boss2 = mock.add_npc("boss_npc", "boss2_sid", { community = "bandit" })
qs.tokens.k.w.id = boss2:id()	-- retarget the token for the second half of the check
boss2:kill(db.actor)
mock.ticks(2)
check(core.quest_status(UK) == "completed", "killed by the actor -> done -> completed")
-- dialog.force / dialog.break
core.run_actions(ctxw, { { kind = "dialog.force", params = { npc = { story = "esc_2_12_stalker_wolf" }, allow_break = false } } }, "enter")
check(#mock.forced_talks == 1 and mock.forced_talks[1].id == wolf:id() and mock.forced_talks[1].disable_break == true and mock.talking, "dialog.force -> run_talk_dialog(npc, disable_break)")
core.run_actions(core.make_ctx(UID_B, "hunt", wolf), { { kind = "dialog.break", params = {} } }, "enter")
check(not mock.talking, "dialog.break closed the talk")
if (failed > 0) then fail_dump() end

-- ============================================================================ (r) topic ordering, repeatable topics, talk events
section("(r) topics of several quests in uid order, once=false topic with cond, root-only topic, talk_started/talk_ended")
setup()
mock.overrides["mod_a/zz_second.nqasset"] = [[return { nq = 1, id = "zz_second", vars = { talks = 0, ends = 0, passes = 0, ready = false }, nodes = {
	{ id = "start", kind = "trigger.start", out = { next = { "rep", "solo" } } },
	{ id = "rep", kind = "dialog.topic", once = false, params = { npc = { story = "esc_2_12_stalker_wolf" }, text = "Повторяемая тема." },
	  cond = { { kind = "var", params = { name = "ready", op = "eq", value = true } } },
	  on_exit = { { kind = "var.add", params = { name = "passes", delta = 1 } } },
	  out = { next = "r1", done = "after" } },
	{ id = "r1", kind = "dialog.npc_phrase", params = { text = "Снова ты." } },
	{ id = "after", kind = "flow.step", once = false, on_enter = { { kind = "news.tip", params = { text = "после темы" } } } },
	{ id = "solo", kind = "dialog.topic", params = { npc = { story = "esc_2_12_stalker_wolf" }, text = "Просто фраза без ответа." }, out = { done = "solo_done" } },
	{ id = "solo_done", kind = "flow.step", on_enter = { { kind = "news.tip", params = { text = "solo done" } } } },
	{ id = "on_talk", kind = "trigger.when", params = { ["repeat"] = true }, cond = { { kind = "event.talk_started", params = { npc = { story = "esc_2_12_stalker_wolf" } } } }, out = { next = "cnt" } },
	{ id = "cnt", kind = "flow.step", once = false, on_enter = { { kind = "var.add", params = { name = "talks", delta = 1 } } } },
	{ id = "on_end", kind = "trigger.when", params = { ["repeat"] = true }, cond = { { kind = "event.talk_ended", params = { npc = { story = "esc_2_12_stalker_wolf" } } } }, out = { next = "cnt2" } },
	{ id = "cnt2", kind = "flow.step", once = false, on_enter = { { kind = "var.add", params = { name = "ends", delta = 1 } } } },
} }]]
mock.first_update()
core = xms_nq
local UZ = "mod_a.zz_second"
local D_REP, D_SOLO = "nq." .. UZ .. ".rep", "nq." .. UZ .. ".solo"
qs = core.quest_state(UZ)
check(qs and qs.tokens.rep ~= nil and qs.tokens.solo ~= nil, "both topics wait")
mock.talk_open(wolf)
ids = mock.talk_topics()
check(#ids == 2 and ids[1] == D_MEET and ids[2] == D_SOLO, "uid order: dialog_branching.meet before zz_second.solo; rep hidden by its cond (" .. table.concat(ids, ",") .. ")")
mock.talk_topics()
mock.ticks(1)
check(core.quest_state(UZ).vars.talks == 1, "talk_started once per talk window even though the list was asked twice")
core.set_var(UZ, "ready", true)
ids = mock.talk_topics()
check(#ids == 3 and ids[2] == D_REP and ids[3] == D_SOLO, "cond true: rep appears in node order (" .. table.concat(ids, ",") .. ")")
-- repeatable topic: leaf said -> on_exit + done pin, token stays, topic offered again
mock.talk_start(D_REP)
check(mock.talk.log[#mock.talk.log].id == "r1" and mock.talk.current == nil, "r1 leaf said")
qs = core.quest_state(UZ)
check(qs.vars.passes == 1, "topic on_exit ran (synchronously, repeatable path)")
mock.tick(50)
qs = core.quest_state(UZ)
check(qs.tokens.rep ~= nil and qs.done.rep == nil, "token stays on the repeatable topic")
check(mock.news_has(mock.cp("после темы")), "done pin target entered")
check(has(mock.talk_topics(), D_REP), "repeatable topic offered again")
mock.talk_start(D_REP)
mock.tick(50)
check(core.quest_state(UZ).vars.passes == 2 and mock.news_count(mock.cp("после темы")) == 2, "second pass")
-- topic without phrases (W012): the root is the leaf
mock.talk_start(D_SOLO)
check(mock.talk.current == nil, "root said, dialog finished at once")
mock.tick(50)
qs = core.quest_state(UZ)
check(qs.tokens.solo == nil and qs.done.solo == "dialog.topic" and mock.news_has("solo done"), "root-only topic passed -> done pin")
mock.talk_close()
mock.ticks(1)
check(core.quest_state(UZ).vars.ends == 1, "talk_ended once")
mock.talk_open(wolf)
mock.talk_topics()
mock.talk_close()
mock.ticks(1)
qs = core.quest_state(UZ)
check(qs.vars.talks == 2 and qs.vars.ends == 2, "second talk counted")
if (failed > 0) then fail_dump() end

-- ============================================================================ (s) trigger.when "repeat"
-- The parameter is a Lua keyword, so it only reads back as params["repeat"]; the edge state
-- (trig.last) must latch for a one-shot trigger and re-arm for a repeating one, on both the
-- polled path and the event path.
section("(s) trigger.when repeat: rising edge, latch when repeat=false, re-arm when true")
setup()
local function trig_quest(id, params, cond)
	return "return { nq = 1, id = \"" .. id .. "\", vars = { n = 0 }, nodes = {\n" ..
		"{ id = \"t\", kind = \"trigger.when\", params = " .. params .. ", cond = " .. cond .. ", out = { next = \"s\" } },\n" ..
		"{ id = \"s\", kind = \"flow.step\", on_enter = { { kind = \"var.add\", params = { name = \"n\", delta = 1 } } } },\n} }"
end
local C_ITEM = [[{ { kind = "has_item", params = { section = "bread" } } }]]
local C_SIG = [[{ { kind = "event.signal", params = { name = "go" } } }]]
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/lvl_once.nqasset"] = trig_quest("lvl_once", "{}", C_ITEM)
mock.overrides["mod_a/lvl_rep.nqasset"] = trig_quest("lvl_rep", [[{ ["repeat"] = true }]], C_ITEM)
mock.overrides["mod_a/ev_once.nqasset"] = trig_quest("ev_once", "{}", C_SIG)
mock.overrides["mod_a/ev_rep.nqasset"] = trig_quest("ev_rep", [[{ ["repeat"] = true }]], C_SIG)
mock.overrides["mod_a/ev_cd.nqasset"] = trig_quest("ev_cd", [[{ ["repeat"] = true, cooldown = { seconds = 1 } }]], C_SIG)
mock.first_update()
core = xms_nq
local function hits(id) local q = core.quest_state("mod_a." .. id) return q and q.vars.n end
local function edge(id) local q = core.quest_state("mod_a." .. id) return q and q.trig.t and q.trig.t.last end
local function signal()
	core.emit({ name = "signal", signal = "go", module = "mod_a" })
	mock.ticks(2)
end

check(core.quest_def("mod_a.lvl_rep").node_by_id.t.params["repeat"] == true, "repeat survives the loader as params['repeat']")
check(core.quest_def("mod_a.lvl_once").node_by_id.t.params["repeat"] == false, "repeat defaults to false from the catalog")
check(hits("lvl_once") == 0 and edge("lvl_once") == false, "armed: edge starts false, nothing fired")

-- polled path: rising edge
local loaf = mock.add_item("bread")
mock.ticks(2)
check(hits("lvl_once") == 1 and hits("lvl_rep") == 1, "polled: both fire on the rising edge")
check(edge("lvl_once") == true and edge("lvl_rep") == true, "polled: edge latched after firing")
mock.ticks(3)
check(hits("lvl_rep") == 1, "polled: level stays true -> no refire")
-- falling edge: only the repeating trigger re-arms
mock.remove_item(loaf)
mock.ticks(2)
check(edge("lvl_rep") == false, "polled: repeat trigger re-armed on the falling edge")
check(edge("lvl_once") == true, "polled: one-shot trigger stays latched on the falling edge")
mock.add_item("bread")
mock.ticks(2)
check(hits("lvl_rep") == 2, "polled: repeat trigger fires on the second rising edge")
check(hits("lvl_once") == 1, "polled: one-shot trigger does not fire twice")

-- event path: an event cond is true only for its instant, so a repeat trigger re-arms at once
signal()
check(hits("ev_once") == 1 and hits("ev_rep") == 1 and hits("ev_cd") == 1, "event: all three fire on the first signal")
check(edge("ev_once") == true, "event: one-shot trigger latched")
check(edge("ev_rep") == false, "event: repeat trigger re-armed for the next event")
signal()
check(hits("ev_once") == 1, "event: one-shot trigger does not fire on the second signal")
check(hits("ev_rep") == 2, "event: repeat trigger fires on the second signal")
check(hits("ev_cd") == 1, "event: second signal inside the cooldown is swallowed")
mock.ticks(10)
signal()
check(hits("ev_cd") == 2, "event: fires again once the cooldown expired")
check(core.quest_status("mod_a.ev_once") == "completed", "one-shot trigger quest completes when nothing is armed")
check(core.quest_status("mod_a.ev_rep") == "active", "repeat trigger keeps its quest active")
if (failed > 0) then fail_dump() end

-- ============================================================================ (t) cp1251 conversion
section("(t) texts of the assets reach the engine in the page of its texts")

local function B(...)
	local t = { ... }
	for i = 1, #t do t[i] = string.char(t[i]) end
	return table.concat(t)
end

-- setup() rebuilds the script namespaces, so the reference quests are reloaded first and every
-- name below comes from the fresh state.
setup()
mock.first_update()
local u = xms_nq_util
local conv, lost = u.to_cp1251(B(208, 161, 208, 187, 209, 139, 209, 136, 208, 176, 208, 187))	-- "Слышал"
check(conv == B(209, 235, 251, 248, 224, 235) and lost == 0, "cyrillic converts to cp1251")
conv, lost = u.to_cp1251(B(208, 129, 209, 145))													-- "Ёё"
check(conv == B(168, 184) and lost == 0, "Ё/ё take their cp1251 slots")
conv, lost = u.to_cp1251(B(226, 128, 148, 226, 132, 150, 226, 128, 166))						-- "—№…"
check(conv == B(151, 185, 133) and lost == 0, "punctuation outside the cyrillic block converts")
conv, lost = u.to_cp1251("plain ascii")
check(conv == "plain ascii" and lost == 0, "ascii passes through untouched")
conv, lost = u.to_cp1251(B(240, 159, 146, 128))													-- an emoji
check(conv == "?" and lost == 1, "a character with no cp1251 equivalent becomes '?' and is counted")

-- The whole load path: a reference quest's title and a topic text must reach the runtime as cp1251,
-- with no UTF-8 lead byte left anywhere. Earlier sections replaced mod_a with inline assets, so the
-- example quests are loaded again first.
setup()
mock.first_update()
local qd = xms_nq.quest_def("mod_a.dialog_branching")
local topic = qd and qd.node_by_id and qd.node_by_id.meet
local lead = "[" .. B(208, 209) .. "][" .. string.char(128) .. "-" .. string.char(191) .. "]"
check(qd ~= nil and string.sub(qd.title, 1, 4) == B(196, 238, 235, 227), "quest title loaded as cp1251")
check(qd ~= nil and not string.find(qd.title, lead), "quest title carries no UTF-8 lead pair")
check(topic ~= nil and not string.find(topic.params.text, lead), "topic text carries no UTF-8 lead pair")
check(topic ~= nil and string.sub(topic.params.text, 1, 6) == B(209, 235, 251, 248, 224, 235),
	"topic text is the cp1251 form of the asset's UTF-8")
if (failed > 0) then fail_dump() end

-- ============================================================================ (u) item.give ammo
-- `count` is whole items on both transfer paths, so for ammo it is whole boxes. Outside a dialog the
-- give goes through util.give_items -> create_ammo, which counts ROUNDS; inside one through
-- dialogs.relocate_item_section_to_actor, which creates whole objects. The totals must not disagree.
section("(u) item.give: count is whole boxes for ammo, on the world path and in a dialog")
setup()
mock.first_update()
core = xms_nq
local AMMO, BOX, NBOX = "ammo_9x18_fmj", 30, 2
local ctxg = core.make_ctx(UID_B, "hunt")				-- no npc and nobody talking -> world path
core.run_actions(ctxg, { { kind = "item.give", params = { section = AMMO, count = NBOX } } }, "enter")
local w_rounds, w_objs = mock.ammo_rounds(AMMO), mock.count_items(AMMO)
check(w_rounds == NBOX * BOX, "world item.give: count=2 -> 2 boxes = 60 rounds (" .. w_rounds .. ")")
check(w_objs == NBOX, "world item.give: 2 ammo objects (" .. w_objs .. ")")
core.run_actions(ctxg, { { kind = "item.give", params = { section = "wpn_pm", count = 3 } } }, "enter")
check(mock.count_items("wpn_pm") == 3, "world item.give: a non-ammo section gives count objects (" .. mock.count_items("wpn_pm") .. ")")
-- the same section and the same count inside a dialog must land on the same totals
mock.talk_open(wolf)
local ctxt = core.make_ctx(UID_B, "hunt", wolf)
core.run_actions(ctxt, { { kind = "item.give", params = { section = AMMO, count = NBOX } } }, "enter")
local d_rounds, d_objs = mock.ammo_rounds(AMMO) - w_rounds, mock.count_items(AMMO) - w_objs
check(d_rounds == NBOX * BOX, "dialog item.give: count=2 -> 2 boxes = 60 rounds (" .. d_rounds .. ")")
check(d_rounds == w_rounds and d_objs == w_objs, "both paths agree on count=2 (world " .. w_rounds .. "r/" .. w_objs .. "o, dialog " .. d_rounds .. "r/" .. d_objs .. "o)")
core.run_actions(ctxt, { { kind = "item.give", params = { section = "wpn_pm", count = 3 } } }, "enter")
check(mock.count_items("wpn_pm") == 6, "dialog item.give: a non-ammo section gives count objects (" .. mock.count_items("wpn_pm") .. ")")
mock.talk_close()
-- a box_size that cannot be read must degrade to whole objects, never to nothing
local BAD = "ammo_broken_box"
core.run_actions(ctxg, { { kind = "item.give", params = { section = BAD, count = NBOX } } }, "enter")
check(mock.count_items(BAD) == NBOX, "unreadable box_size falls back to count objects (" .. mock.count_items(BAD) .. ")")
check(mock.relocated("in", BAD) ~= nil, "unreadable box_size still reported a transfer (give_items returned > 0)")
if (failed > 0) then fail_dump() end

-- ============================================================================ (v) trigger.when "off"
-- The falling edge is a second pin, not a second firing: it routes without counting in `fired`,
-- it is owed at most once per rising edge, and only a wired `off` keeps a spent trigger polled
-- (and its quest active). The owed edge is plain state in qs.trig, so it rides through a save -
-- and a save written before all this simply owes nothing.
section("(v) trigger.when off: falling edge, once per rising edge, only when wired, saved")
setup()
local function off_quest(id, params, cond, out, with_gone)
	local nodes = "{ id = \"t\", kind = \"trigger.when\", params = " .. params .. ", cond = " .. cond .. ", out = " .. out .. " },\n" ..
		"{ id = \"on\", kind = \"flow.step\", on_enter = { { kind = \"var.add\", params = { name = \"n\", delta = 1 } } } },\n"
	if (with_gone) then
		nodes = nodes .. "{ id = \"gone\", kind = \"flow.step\", on_enter = { { kind = \"var.add\", params = { name = \"g\", delta = 1 } } } },\n"
	end
	return "return { nq = 1, id = \"" .. id .. "\", vars = { n = 0, g = 0 }, nodes = {\n" .. nodes .. "} }"
end
local C_BREAD = [[{ { kind = "has_item", params = { section = "bread" } } }]]
local C_PM = [[{ { kind = "has_item", params = { section = "wpn_pm" } } }]]
local C_BAND = [[{ { kind = "has_item", params = { section = "bandage" } } }]]
local C_NEVER = [[{ { kind = "has_item", params = { section = "vodka" } } }]]
local OUT_BOTH, OUT_NEXT = [[{ next = "on", off = "gone" }]], [[{ next = "on" }]]
local REP = [[{ ["repeat"] = true }]]
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/off_once.nqasset"] = off_quest("off_once", "{}", C_BREAD, OUT_BOTH, true)
mock.overrides["mod_a/off_rep.nqasset"] = off_quest("off_rep", REP, C_BREAD, OUT_BOTH, true)
mock.overrides["mod_a/off_plain.nqasset"] = off_quest("off_plain", "{}", C_BREAD, OUT_NEXT, false)
mock.overrides["mod_a/off_never.nqasset"] = off_quest("off_never", "{}", C_NEVER, OUT_BOTH, true)
mock.overrides["mod_a/off_pre.nqasset"] = off_quest("off_pre", "{}", C_PM, OUT_BOTH, true)
mock.overrides["mod_a/off_old.nqasset"] = off_quest("off_old", "{}", C_BAND, OUT_BOTH, true)
local pm = mock.add_item("wpn_pm")		-- already true when the triggers are armed
mock.first_update()
core = xms_nq
local function V(id, v) local q = core.quest_state("mod_a." .. id) return q and q.vars[v] end
local function owe(id) local q = core.quest_state("mod_a." .. id) return q and q.trig.t and q.trig.t.owe end
local function st(id) return core.quest_status("mod_a." .. id) end

check(has(core.quest_def("mod_a.off_once").node_by_id.t.spec.pins, "off"), "the catalog declares the off pin")
local off_errs = 0
for _, p in ipairs(core.quest_def("mod_a.off_once").problems) do
	if (p.severity == "E") then off_errs = off_errs + 1 end
end
check(off_errs == 0, "wiring off is not an error for the loader")
mock.ticks(2)
check(V("off_pre", "n") == 1 and V("off_pre", "g") == 0, "a condition already true at arm fires next and no spurious off")
check(owe("off_pre") == "off", "the rising edge owes the falling one")
check(V("off_never", "n") == 0 and V("off_never", "g") == 0 and owe("off_never") == nil, "a condition that was never true owes nothing")

-- rising edge
local loaf = mock.add_item("bread")
mock.ticks(2)
check(V("off_once", "n") == 1 and V("off_rep", "n") == 1 and V("off_plain", "n") == 1, "rising edge: next on all three")
check(V("off_once", "g") == 0 and V("off_rep", "g") == 0, "no off while the condition holds")
check(st("off_plain") == "completed", "an unwired off changes nothing: the spent one-shot quest completes as before")
check(st("off_once") == "active" and owe("off_once") == "off", "a wired off keeps the spent trigger and its quest alive")
mock.ticks(4)
check(V("off_once", "g") == 0 and V("off_rep", "g") == 0, "still no off several polls later")

-- falling edge
mock.remove_item(loaf)
mock.ticks(2)
check(V("off_once", "g") == 1 and V("off_rep", "g") == 1, "falling edge: off fires, one-shot trigger included")
check(V("off_once", "n") == 1 and V("off_rep", "n") == 1, "the falling edge is not a second firing")
local qso = core.quest_state("mod_a.off_once")
check(qso.fired.t == 1 and qso.done.t == nil, "off did not count in fired and did not mark the node done")
check(owe("off_once") == nil, "nothing is owed once the off went out")
mock.ticks(4)
check(V("off_once", "g") == 1 and V("off_rep", "g") == 1, "off fires at most once per rising edge")
check(st("off_once") == "completed", "the quest ends on the check right after its last edge")

-- the repeat trigger goes round again, the finished one stays put
local loaf2 = mock.add_item("bread")
mock.ticks(2)
check(V("off_rep", "n") == 2 and V("off_rep", "g") == 1, "repeat trigger: second rising edge")
check(V("off_once", "n") == 1 and V("off_once", "g") == 1, "the finished quest does not move")
mock.remove_item(loaf2)
mock.ticks(2)
check(V("off_rep", "g") == 2, "repeat trigger: second falling edge")

-- save / load with the edge still owed (off_pre is holding its pistol)
mock.reload()
mock.first_update()
core = xms_nq
mock.ticks(1)
check(st("off_pre") == "active" and owe("off_pre") == "off", "the owed falling edge survives a load")
mock.remove_item(pm)
mock.ticks(2)
check(V("off_pre", "g") == 1 and V("off_pre", "n") == 1, "the reloaded trigger is polled again and delivers its off")
check(st("off_pre") == "completed", "and the quest ends there")

-- a save written before the off pin: the trigger is spent and owes nothing
local band = mock.add_item("bandage")
mock.ticks(2)
check(V("off_old", "n") == 1 and owe("off_old") == "off", "off_old fired and owes its edge")
core.quest_state("mod_a.off_old").trig.t.owe = nil		-- the field an older save simply does not have
mock.reload()
mock.first_update()
core = xms_nq
mock.ticks(1)
check(st("off_old") == "completed", "an older save: the spent trigger is torn down exactly as it used to be")
mock.remove_item(band)
mock.ticks(2)
check(V("off_old", "g") == 0, "and no off arrives out of nowhere")
if (failed > 0) then fail_dump() end

-- ============================================================================ (w) objective.fetch forms
-- The plain section+count form is untouched (section (a) drives it end to end); these are the two
-- forms that follow concrete objects: one named item, and "only what came out of THIS container".
section("(w) objective.fetch: a named item, a named container, and an identical item from elsewhere")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/f_item.nqasset"] = [[return { nq = 1, id = "f_item", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "make" } },
	{ id = "make", kind = "flow.step", on_enter = { { kind = "item.spawn", params = { section = "bread", where = { place = { level = "l01_escape", pos = { 10, 0, 10 } } }, ref = "prize" } } }, out = { next = "get" } },
	{ id = "get", kind = "objective.fetch", params = { items = { { item = { ref = "prize" } } } }, out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
-- a mixed list: THE document plus two medkits of any origin, one node
mock.overrides["mod_a/f_story.nqasset"] = [[return { nq = 1, id = "f_story", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "get" } },
	{ id = "get", kind = "objective.fetch",
	  params = { items = { { item = { story = "quest_doc" } }, { section = "medkit", count = 2 } } },
	  out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.overrides["mod_a/f_from.nqasset"] = [[return { nq = 1, id = "f_from", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "loot" } },
	{ id = "loot", kind = "objective.fetch", params = { section = "bread", count = 2, from = { story = "wolf_stash" } }, out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.overrides["mod_a/f_plain.nqasset"] = [[return { nq = 1, id = "f_plain", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "get" } },
	{ id = "get", kind = "objective.fetch", params = { section = "vodka", count = 2 }, out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
local stash = mock.add_container("inventory_box", "wolf_stash")
for _ = 1, 3 do mock.put_in_container(stash, "bread") end
local decoy = mock.add_container("inventory_box", "decoy_stash")	-- the same bread, the wrong box
mock.put_in_container(decoy, "bread")
local doc = mock.new_se("wpn_pm", nil, 1, 1, nil)
mock.sor:register(doc.id, "quest_doc")
mock.first_update()
core = xms_nq
local UFI, UFS, UFF, UFP = "mod_a.f_item", "mod_a.f_story", "mod_a.f_from", "mod_a.f_plain"
local keys = xms_nq_util.count_keys
local function tok_of(uid, node) local q = core.quest_state(uid) return q and q.tokens[node] or nil end
qs = core.quest_state(UFI)
local prize_id = qs.refs.prize and qs.refs.prize.id
check(qs.tokens.get ~= nil and prize_id ~= nil and mock.se[prize_id] ~= nil, "fetch by item waits on the object item.spawn created")
check(tok_of(UFF, "loot") ~= nil and tok_of(UFF, "loot").w.cid == stash.id, "fetch from container resolved the stash by story id")
check(keys(tok_of(UFF, "loot").w.fs.bread.seen) == 3, "the three loaves inside the stash are watched (" .. keys(tok_of(UFF, "loot").w.fs.bread.seen) .. ")")
-- the negative case: an identical item that never was in the stash and is not the named object
mock.add_item("bread", true)
mock.ticks(2)
check(tok_of(UFI, "get") ~= nil, "another bread does not satisfy fetch by item")
check(tok_of(UFF, "loot") ~= nil and (tok_of(UFF, "loot").w.fs.bread.n or 0) == 0, "and it does not count towards the container either")
mock.pick_up(mock.se[prize_id], true)
mock.ticks(2)
check(core.quest_status(UFI) == "completed", "picking up that exact object completes fetch by item")
check(tok_of(UFS, "get") ~= nil, "the mixed list still waits")
mock.pick_up(doc, true)
mock.ticks(2)
check(tok_of(UFS, "get") ~= nil, "THE document alone is not enough - the medkit line is open")
mock.add_item("medkit", true)
mock.add_item("medkit", true)
mock.ticks(2)
check(core.quest_status(UFS) == "completed", "the concrete object plus two medkits of any origin complete the one node")
-- looting the container itself
mock.loot(stash, "bread", true)
mock.ticks(2)
check(tok_of(UFF, "loot") ~= nil and tok_of(UFF, "loot").w.fs.bread.n == 1, "one loaf out of the stash counted (" .. tostring(tok_of(UFF, "loot").w.fs.bread.n) .. ")")
check(keys(tok_of(UFF, "loot").w.fs.bread.seen) == 2, "two loaves left inside the stash")
check(mock.count_items("bread") == 3, "the actor carries three loaves, only one of them from the stash")
mock.save()
check(xms_nq_util.decode(mock.blobs["xms.nq"]).quests[UFF].tokens.loot.w.fs.bread.n == 1, "the container counter is in the save")
mock.loot(decoy, "bread", true)
mock.ticks(2)
check(tok_of(UFF, "loot") ~= nil and tok_of(UFF, "loot").w.fs.bread.n == 1, "an identical loaf out of another container does not count")
mock.reload()
mock.first_update()
core = xms_nq
check(tok_of(UFF, "loot") ~= nil and tok_of(UFF, "loot").w.fs.bread.n == 1, "the container counter survived save/load")
mock.add_item("bread", true)
mock.ticks(2)
check(tok_of(UFF, "loot") ~= nil and tok_of(UFF, "loot").w.fs.bread.n == 1, "a bread from elsewhere after the load still does not count")
mock.loot(stash, "bread", true)
mock.ticks(2)
check(core.quest_status(UFF) == "completed", "the second loaf from the stash completes it")
-- and the original form is exactly what it was
check(tok_of(UFP, "get") ~= nil, "plain section+count fetch waiting")
mock.add_item("vodka", true)
mock.ticks(2)
check(tok_of(UFP, "get") ~= nil, "one bottle is not enough")
mock.add_item("vodka", true)
mock.ticks(2)
check(core.quest_status(UFP) == "completed", "plain section+count fetch behaves as before")
-- E022: the forms are mutually exclusive and one of them is required
local function fetch_codes(params)
	local q = xms_nq_load.load_asset("mod_x", "inline.nqasset",
		"return { nq = 1, id = \"x\", nodes = {\n" ..
		"{ id = \"s\", kind = \"trigger.start\", out = { next = \"g\" } },\n" ..
		"{ id = \"g\", kind = \"objective.fetch\", params = " .. params .. ", out = { done = \"e\" } },\n" ..
		"{ id = \"e\", kind = \"flow.end\" },\n} }")
	local set = {}
	for _, p in ipairs(q.problems) do set[p.code] = (set[p.code] or 0) + 1 end
	return set
end
check(fetch_codes([[{ section = "bread", count = 2 }]]).E022 == nil, "section+count is a valid form")
check(fetch_codes([[{ section = "bread", from = { story = "box" } }]]).E022 == nil, "section+from is a valid form")
check(fetch_codes([[{ items = { { item = { story = "doc" } } } }]]).E022 == nil, "a concrete-object row alone is a valid form")
check(fetch_codes([[{ items = { { item = { story = "doc" } }, { section = "medkit", count = 2 } } }]]).E022 == nil, "a mixed list is a valid form")
check(fetch_codes([[{ item = { story = "doc" } }]]).E006 == 1, "the old top-level item is named as gone -> E006")
check(fetch_codes([[{ section = "bread", items = { { section = "medkit" } } }]]).E022 == 1, "section next to items -> E022")
check(fetch_codes([[{ items = { { section = "bread" } }, count = 2 }]]).E022 == 1, "count next to items -> E022")
check(fetch_codes([[{ from = { story = "box" } }]]).E022 == 1, "from without a form -> E022")
check(fetch_codes([[{ items = { { item = { story = "doc" } } }, spawn = { place = { level = "l01_escape", pos = { 0, 0, 0 } } } }]]).E022 == 1, "spawn over a concrete-object row -> E022")
check(fetch_codes([[{ items = { { item = { story = "doc" }, section = "bread" } } }]]).E006 == 1, "a row with both kinds at once -> E006")
if (failed > 0) then fail_dump() end

-- ============================================================================ (x) objective.kill_count
section("(x) objective.kill_count: no filter, community, section, by_actor, counter across a save")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
local function kc_quest(id, params)
	return "return { nq = 1, id = \"" .. id .. "\", nodes = {\n" ..
		"{ id = \"start\", kind = \"trigger.start\", out = { next = \"k\" } },\n" ..
		"{ id = \"k\", kind = \"objective.kill_count\", params = " .. params .. ", out = { done = \"fin\" } },\n" ..
		"{ id = \"fin\", kind = \"flow.end\" },\n} }"
end
mock.overrides["mod_a/kc_any.nqasset"] = kc_quest("kc_any", "{ count = 2 }")
mock.overrides["mod_a/kc_comm.nqasset"] = kc_quest("kc_comm", [[{ count = 2, community = "bandit" }]])
mock.overrides["mod_a/kc_sect.nqasset"] = kc_quest("kc_sect", [[{ count = 1, section = "boss_npc" }]])
mock.overrides["mod_a/kc_other.nqasset"] = kc_quest("kc_other", "{ count = 2, by_actor = false }")
mock.first_update()
core = xms_nq
local function kc_n(id)
	local t = tok_of("mod_a." .. id, "k")
	return t and (t.w.n or 0) or nil
end
check(kc_n("kc_any") == 0 and kc_n("kc_comm") == 0, "counters start at zero")
check(tok_of("mod_a.kc_any", "k").b == true, "kill_count waits")
-- A bandit killed by the player counts everywhere it matches.
local b1 = mock.add_npc("bandit_npc", nil, { community = "bandit" })
b1:kill(db.actor)
mock.ticks(2)
check(kc_n("kc_any") == 1, "unfiltered: the player's kill counted (" .. tostring(kc_n("kc_any")) .. ")")
check(kc_n("kc_comm") == 1, "community filter: a bandit counted")
check(kc_n("kc_other") == 1, "by_actor = false counts the player's kill as well")
mock.save()
check(xms_nq_util.decode(mock.blobs["xms.nq"]).quests["mod_a.kc_any"].tokens.k.w.n == 1, "the counter goes into a save")
-- a kill by somebody else
local s1 = mock.add_npc("stalker_npc", nil, { community = "stalker" })
s1:kill(wolf)
mock.ticks(2)
check(kc_n("kc_any") == 1, "by_actor is on by default: an NPC-on-NPC kill does not count")
check(core.quest_status("mod_a.kc_other") == "completed", "by_actor = false counts a kill by an NPC and completes")
local b2 = mock.add_npc("bandit_npc", nil, { community = "bandit" })
b2:kill(wolf)
mock.ticks(2)
check(kc_n("kc_comm") == 1, "a matching community killed by an NPC does not count either")
-- the counter is part of the token and rides the blob
mock.save()
check(xms_nq_util.decode(mock.blobs["xms.nq"]).quests["mod_a.kc_any"].tokens.k.w.n == 1, "the kill counter is in the save")
mock.reload()
mock.first_update()
core = xms_nq
check(kc_n("kc_any") == 1 and kc_n("kc_comm") == 1, "counters survived save/load")
local s2 = mock.add_npc("stalker_npc", nil, { community = "stalker" })
s2:kill(db.actor)
mock.ticks(2)
check(core.quest_status("mod_a.kc_any") == "completed", "second kill after the load completes the unfiltered quest")
check(kc_n("kc_comm") == 1, "the community filter ignored a stalker")
local b3 = mock.add_npc("bandit_npc", nil, { community = "bandit" })
b3:kill(db.actor)
mock.ticks(2)
check(core.quest_status("mod_a.kc_comm") == "completed", "second bandit completes the community quest")
-- section filter
local dog = mock.add_npc("dog_npc", nil, { community = "monster" })
dog:kill(db.actor)
mock.ticks(2)
check(kc_n("kc_sect") == 0, "section filter ignores another section")
local boss = mock.add_npc("boss_npc", nil, { community = "monolith" })
boss:kill(db.actor)
mock.ticks(2)
check(core.quest_status("mod_a.kc_sect") == "completed", "section filter counted the matching NPC")
-- E022: at most one filter
local function kc_codes(params)
	local q = xms_nq_load.load_asset("mod_x", "inline.nqasset", kc_quest("x", params))
	local set = {}
	for _, p in ipairs(q.problems) do set[p.code] = (set[p.code] or 0) + 1 end
	return set
end
check(kc_codes("{ count = 3 }").E022 == nil, "no filter is fine")
check(kc_codes([[{ community = "bandit" }]]).E022 == nil, "one filter is fine")
check(kc_codes([[{ community = "bandit", section = "x" }]]).E022 == 1, "two filters -> E022")
check(kc_codes([[{ community = "bandit", squad = { story = "sq" }, section = "x" }]]).E022 == 1, "three filters -> one E022")
check(kc_codes("{ count = 0 }").E006 == 1, "count keeps its min=1 -> E006")
if (failed > 0) then fail_dump() end

-- ============================================================================ (x2) kill_count on a squad
section("(x2) objective.kill_count on a quest squad, offline deaths, objective.kill unchanged")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/kc_squad.nqasset"] = [[return { nq = 1, id = "kc_squad", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "make" } },
	{ id = "make", kind = "flow.step", on_enter = { { kind = "spawn.squad", params = { section = "simulation_boar", smart = "esc_smart_terrain_2_12", ref = "gang" } } }, out = { next = "k" } },
	{ id = "k", kind = "objective.kill_count", params = { count = 2, by_actor = false, squad = { ref = "gang" } }, out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.overrides["mod_a/k_plain.nqasset"] = [[return { nq = 1, id = "k_plain", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "k" } },
	{ id = "k", kind = "objective.kill", params = { target = { spawn = { section = "simulation_boar", smart = "esc_smart_terrain_3_16", ref = "herd" } } }, out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
qs = core.quest_state("mod_a.kc_squad")
local gang = qs.refs.gang and mock.se[qs.refs.gang.id]
check(gang ~= nil and #gang._members == 2, "the quest spawned the squad it watches")
check(qs.tokens.k ~= nil and qs.tokens.k.w.sid == gang.id, "kill_count pinned that squad down")
check(keys(qs.tokens.k.w.mem) == 2, "both members are on the watch list (" .. keys(qs.tokens.k.w.mem) .. ")")
local outsider = mock.add_npc("stalker_npc", nil, { community = "stalker" })
outsider:kill(db.actor)
mock.ticks(2)
check(tok_of("mod_a.kc_squad", "k").w.n == 0, "a death outside the squad is filtered out")
mock.kill_member(gang, gang._members[1], wolf)
mock.ticks(2)
check(tok_of("mod_a.kc_squad", "k").w.n == 1, "an online squad death counts once, killer or no killer")
mock.member_die_offline(gang, gang._members[1])
mock.ticks(2)
check(core.quest_status("mod_a.kc_squad") == "completed", "the offline death with no callback was found by the poll")
-- objective.kill on a spawned squad is untouched by any of this
local herd = core.quest_state("mod_a.k_plain").refs.herd
check(herd ~= nil and tok_of("mod_a.k_plain", "k") ~= nil, "objective.kill spawned and waits on its own squad")
mock.squad_die_offline(mock.se[herd.id])
mock.ticks(2)
check(core.quest_status("mod_a.k_plain") == "completed", "objective.kill still completes when its squad is gone")
if (failed > 0) then fail_dump() end

-- ============================================================================ (y) place{ref} and object.remove
-- A quest can now point a place at a thing it created itself, and take it back when
-- the stage is over. Before this, spawn.object could put a restrictor in the world and
-- nothing could aim at it or remove it again.
section("(y) place{ref}: reach a quest-spawned restrictor, then object.remove takes it back")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/zone.nqasset"] = [[return { nq = 1, id = "zone", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "make" } },
	{ id = "make", kind = "flow.step",
	  on_enter = { { kind = "spawn.object", params = { section = "space_restrictor", place = { level = "l01_escape", pos = { 50, 0, 50 } }, ref = "gate" } } },
	  out = { next = "reach" } },
	{ id = "reach", kind = "objective.reach", params = { place = { ref = "gate", radius = 8 } }, out = { done = "clean" } },
	{ id = "clean", kind = "flow.step",
	  on_enter = { { kind = "object.remove", params = { target = { ref = "gate" } } } },
	  out = { next = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
local UZ = "mod_a.zone"
qs = core.quest_state(UZ)
local gate = qs.refs.gate and qs.refs.gate.id
check(gate ~= nil and mock.se[gate] ~= nil, "spawn.object created the restrictor and remembered it as a ref")
check(qs.tokens.reach ~= nil, "objective.reach waits on a place that names that ref")
mock.move_actor(300, 0, 300)
mock.ticks(2)
check(core.quest_state(UZ).tokens.reach ~= nil, "standing far away does not satisfy it")
mock.move_actor(52, 0, 51)
mock.ticks(2)
check(core.quest_status(UZ) == "completed", "walking into the quest-made zone completes the objective")
check(mock.se[gate] == nil, "object.remove took the restrictor back out of the world")
check(core.quest_state(UZ).refs.gate == nil, "and cleared the ref, so nothing can resolve a dead id")
if (failed > 0) then fail_dump() end

-- ============================================================================ (z) task sub-objectives
-- One PDA task with several steps, each with its own text and its own map spot. Before
-- this, "collect X, collect Y, talk to Z" needed a whole quest per step.
section("(z) task objectives: own spots, own states, the task outlives them, saved")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/steps.nqasset"] = [[return { nq = 1, id = "steps",
	tasks = {
		gather = {
			title = "Собрать снаряжение", type = "storyline",
			objectives = {
				{ id = "bread",  title = "Найти хлеб",  target = { story = "wolf" } },
				{ id = "medkit", title = "Найти аптечку" },
				{ id = "talk",   title = "Доложить" },
			},
		},
	},
	nodes = {
		{ id = "start", kind = "trigger.start", on_enter = { { kind = "task.give", params = { task = "gather" } } }, out = { next = "w" } },
		{ id = "w", kind = "wait.when", cond = { { kind = "has_item", params = { section = "bread" } } }, out = { done = "one" } },
		{ id = "one", kind = "flow.step",
		  on_enter = { { kind = "task.objective_complete", params = { task = "gather", objective = "bread" } },
		               { kind = "task.set_objective_target", params = { task = "gather", objective = "medkit", target = { story = "wolf" } } } },
		  out = { next = "w2" } },
		{ id = "w2", kind = "wait.when",
		  cond = { { kind = "objective_status", params = { task = "gather", objective = "bread", is = "completed" } },
		           { kind = "has_item", params = { section = "medkit" } } },
		  out = { done = "two" } },
		{ id = "two", kind = "flow.step",
		  on_enter = { { kind = "task.objective_complete", params = { task = "gather", objective = "medkit" } },
		               { kind = "task.set_objective_text", params = { task = "gather", objective = "talk", new_title = "Вернуться к Волку" } } },
		  out = { next = "fin" } },
		{ id = "fin", kind = "flow.end" },
	},
} ]]
local wolf_se = mock.new_se("stalker", nil, 1, 1, nil)
mock.sor:register(wolf_se.id, "wolf")
mock.first_update()
core = xms_nq
local US = "mod_a.steps"
local t = mock.task_by_id("nq." .. US .. ".gather")
check(t ~= nil and t:get_objectives_cnt() == 3, "the task went into the PDA carrying its three steps")
check(t:get_objective(1) ~= nil and t:get_objective(1):get_title() == mock.cp("Найти хлеб"), "step one kept its own title")
check(t:get_objective(1):get_map_object_id() == wolf_se.id, "and its own map spot, separate from the task's")
check(t:get_objective(2):get_map_object_id() == 65535, "a step with no target has no spot")
qs = core.quest_state(US)
check(qs.objectives.gather.bread == "active" and qs.objectives.gather.talk == "active", "every step starts active")
mock.add_item("bread", true)
mock.ticks(2)
check(qs.objectives.gather.bread == "completed", "the first step is completed on its own")
check(t:get_objective(1):get_state() == task.completed, "and the engine objective says so")
check(t:get_state() == task.in_progress, "while the task itself stays in progress")
check(t:get_objective(2):get_map_object_id() == wolf_se.id, "set_objective_target moved the second step's spot")
mock.add_item("medkit", true)
mock.ticks(2)
check(qs.objectives.gather.medkit == "completed", "objective_status let the graph wait on step one before step two")
check(t:get_objective(3):get_title() == mock.cp("Вернуться к Волку"), "set_objective_text rewrote the third step")
check(qs.objectives.gather.talk == "active", "the untouched step is still active")
-- the steps survive a save like every other piece of quest state
mock.reload()
mock.first_update()
core = xms_nq
qs = core.quest_state(US)
check(qs.objectives and qs.objectives.gather and qs.objectives.gather.bread == "completed",
	"step states came back after a save/load")
local t2 = mock.task_by_id("nq." .. US .. ".gather")
check(t2 ~= nil and t2:get_objectives_cnt() == 3, "and the PDA task still carries its three steps")
if (failed > 0) then fail_dump() end

-- ============================================================================ (z2) restrictors by name
-- The name the author picks is the name the scene shows. The game does not always have
-- it under that name: a module's objects are composed in as "<module>.<op>", and
-- db.zone_by_name only holds restrictors that are online at all.
section("(z2) place{restrictor}: offline, and under the name the composer gave it")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/gate.nqasset"] = [[return { nq = 1, id = "gate",
	tasks = { go = { title = "Дойти", target = { restrictor = "esc_test_point" } } },
	nodes = {
		{ id = "start", kind = "trigger.start", on_enter = { { kind = "task.give", params = { task = "go" } } }, out = { next = "r" } },
		{ id = "r", kind = "objective.reach", params = { place = { restrictor = "esc_test_point", radius = 6 } }, out = { done = "fin" } },
		{ id = "fin", kind = "flow.end" },
	},
} ]]
-- named the way xms_spawn_composer names a module's own object, and still offline
local gate = mock.add_restrictor("mod_a.esc_test_point", vector():set(40, 0, 40), false)
mock.first_update()
core = xms_nq
local UG = "mod_a.gate"
local t = mock.task_by_id("nq." .. UG .. ".go")
check(t ~= nil and t:get_map_object_id() == gate.id,
	"the task marker found the restrictor offline, under its composed name")
check(core.quest_state(UG).tokens.r ~= nil, "objective.reach is waiting")
mock.move_actor(300, 0, 300)
mock.ticks(2)
check(core.quest_state(UG).tokens.r ~= nil, "standing far away does not satisfy it")
mock.move_actor(42, 0, 41)
mock.ticks(2)
check(core.quest_status(UG) == "completed", "walking in completes it with no zone object at all")
-- and an online zone still answers through its own shape
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/gate2.nqasset"] = [[return { nq = 1, id = "gate2", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "r" } },
	{ id = "r", kind = "objective.reach", params = { place = { restrictor = "esc_ring" } }, out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.add_restrictor("esc_ring", vector():set(0, 0, 0), true, 4)
mock.move_actor(50, 0, 50)		-- the actor starts at the origin, which is inside it
mock.first_update()
core = xms_nq
mock.ticks(2)
check(core.quest_state("mod_a.gate2").tokens.r ~= nil, "outside the online zone it keeps waiting")
mock.move_actor(1, 0, 1)
mock.ticks(2)
check(core.quest_status("mod_a.gate2") == "completed", "inside its shape it completes")
if (failed > 0) then fail_dump() end

-- ============================================================================ (z3) clearing a marker that is gone
-- A trigger's falling edge routinely lands after the task it watched was completed.
-- Clearing a marker then is not a mistake - the marker went with the task.
section("(z3) task.set_target with no target on a finished task is quiet")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/late.nqasset"] = [[return { nq = 1, id = "late",
	tasks = { job = { title = "Работа" } },
	nodes = {
		{ id = "start", kind = "trigger.start",
		  on_enter = { { kind = "task.give", params = { task = "job" } },
		               { kind = "task.complete", params = { task = "job" } },
		               { kind = "task.set_target", params = { task = "job" } } },
		  out = { next = "fin" } },
		{ id = "fin", kind = "flow.end" },
	},
} ]]
mock.first_update()
core = xms_nq
local UL = "mod_a.late"
check(core.quest_status(UL) == "completed", "the quest ran through instead of erroring")
check(not mock.log_has("set_target"), "and said nothing about the cleared marker")
-- naming a target the task cannot have is still an authoring mistake
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/late2.nqasset"] = [[return { nq = 1, id = "late2",
	tasks = { job = { title = "Работа" } },
	nodes = {
		{ id = "start", kind = "trigger.start",
		  on_enter = { { kind = "task.give", params = { task = "job" } },
		               { kind = "task.complete", params = { task = "job" } },
		               { kind = "task.set_target", params = { task = "job", target = { story = "wolf" } } } },
		  out = { next = "fin" } },
		{ id = "fin", kind = "flow.end" },
	},
} ]]
mock.first_update()
core = xms_nq
-- the error record is cleared when the token leaves the node, so the log is what
-- proves it was raised
check(mock.log_has("set_target"), "pointing a finished task at a target is still reported")
if (failed > 0) then fail_dump() end

-- ============================================================================ (z4) spawn where I say, stay where I say
-- A squad is created on a smart because that is what gives it something to do, but the
-- author wants it standing somewhere they chose and not wandering off the map.
section("(z4) spawn.squad: place puts them there, restrictor keeps them there")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/ambush.nqasset"] = [[return { nq = 1, id = "ambush", nodes = {
	{ id = "start", kind = "trigger.start",
	  on_enter = { { kind = "spawn.squad", params = {
	      section = "simulation_boar", smart = "esc_smart_terrain_2_12",
	      place = { level = "l01_escape", pos = { 70, 1, 70 } },
	      restrictor = "esc_ring", ref = "ambush" } } },
	  out = { next = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
local ring = mock.add_restrictor("esc_ring", vector():set(70, 0, 70), false)
mock.first_update()
core = xms_nq
local sq = core.quest_state("mod_a.ambush").refs.ambush
check(sq ~= nil, "the squad was created")
local squad = mock.se[sq.id]
local placed, confined = 0, 0
for k in squad:squad_members() do
	local se = k.object or mock.se[k.id]
	if (se and se.position and se.position:distance_to(vector():set(70, 1, 70)) < 0.01) then placed = placed + 1 end
	if (se and se._in_restr) then
		for _, z in ipairs(se._in_restr) do if (z == ring.id) then confined = confined + 1 end end
	end
end
check(placed > 0, "its members stand on the place the quest picked, not on the smart")
check(confined == placed, "and every one of them is confined to the restrictor")
-- the author named that smart, so holding them on it is what they asked for
check(squad.scripted_target == "esc_smart_terrain_2_12", "a smart the author named is still the leash")

-- scattered inside a restrictor, each on its own navmesh point, and spread keeps
-- them off the edges
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/ring.nqasset"] = [[return { nq = 1, id = "ring", nodes = {
	{ id = "start", kind = "trigger.start",
	  on_enter = { { kind = "spawn.squad", params = {
	      section = "simulation_boar", smart = "esc_smart_terrain_2_12",
	      place = { restrictor = "esc_ring", radius = 20 },
	      spread = 0.5, ref = "ring" } } },
	  out = { next = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.add_restrictor("esc_ring", vector():set(100, 0, 100), false)
mock.first_update()
core = xms_nq
local rs = core.quest_state("mod_a.ring").refs.ring
local rsq = rs and mock.se[rs.id]
local seen, far, n = {}, 0, 0
if (rsq) then
	for k in rsq:squad_members() do
		local se = k.object or mock.se[k.id]
		if (se) then
			n = n + 1
			seen[string.format("%d:%d", se.position.x, se.position.z)] = true
			local dx, dz = se.position.x - 100, se.position.z - 100
			if (math.sqrt(dx * dx + dz * dz) > 10.5) then far = far + 1 end
		end
	end
end
check(n > 0, "the scattered squad has members")
check(far == 0, "spread 0.5 of radius 20 keeps every member within ten metres of the centre")
local distinct = 0
for _ in pairs(seen) do distinct = distinct + 1 end
check(distinct > 0, "and each member got its own navmesh point")

-- no smart named at all: the nearest one to the place stands in
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/nosmart.nqasset"] = [[return { nq = 1, id = "nosmart", nodes = {
	{ id = "start", kind = "trigger.start",
	  on_enter = { { kind = "spawn.squad", params = {
	      section = "simulation_boar",
	      place = { level = "l01_escape", pos = { 5, 0, 5 } }, ref = "here" } } },
	  out = { next = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
check(core.quest_state("mod_a.nosmart").refs.here ~= nil,
	"a spawn with a place and no smart still created its squad")
if (failed > 0) then fail_dump() end

-- the member ids of a squad, taken before any of them dies
function util_se_squad(id)
	local out = {}
	local se = mock.se[id]
	if not (se) then return out end
	for k in se:squad_members() do out[#out + 1] = k.id end
	return out
end

-- ============================================================================ (z5) hidden steps
-- A step can be declared hidden and shown later: it runs either way, it just takes no room
-- in the PDA until the quest says so. And because the engine saves a task without its steps,
-- a load has to put them back exactly as the player last saw them.
section("(z5) objective visibility: declared hidden, shown by the quest, and restored after a load")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/hidden.nqasset"] = [[return { nq = 1, id = "hidden",
	tasks = {
		job = {
			title = "Работа", type = "additional",
			objectives = {
				{ id = "open",   title = "Первый шаг" },
				{ id = "secret", title = "Второй шаг", visible = false },
			},
		},
	},
	nodes = {
		{ id = "start", kind = "trigger.start", on_enter = { { kind = "task.give", params = { task = "job" } } }, out = { next = "w" } },
		{ id = "w", kind = "wait.when", cond = { { kind = "has_item", params = { section = "bread" } } }, out = { done = "show" } },
		{ id = "show", kind = "flow.step",
		  on_enter = { { kind = "task.objective_complete", params = { task = "job", objective = "open" } },
		               { kind = "task.set_objective_visible", params = { task = "job", objective = "secret", visible = true } } },
		  out = { next = "hold" } },
		{ id = "hold", kind = "wait.when", cond = { { kind = "has_item", params = { section = "vodka" } } }, out = { done = "fin" } },
		{ id = "fin", kind = "flow.end" },
	},
} ]]
mock.first_update()
core = xms_nq
local UH = "mod_a.hidden"
local th = mock.task_by_id("nq." .. UH .. ".job")
check(th ~= nil and th:get_objectives_cnt() == 2, "both steps went into the task")
check(th:get_objective(1):is_visible(), "the plain step is visible")
check(not th:get_objective(2):is_visible(), "the one declared visible = false is hidden")
mock.add_item("bread", true)
mock.ticks(2)
check(th:get_objective(2):is_visible(), "task.set_objective_visible showed it")
qs = core.quest_state(UH)
check(qs.ovis and qs.ovis.job and qs.ovis.job.secret == true, "and the runtime remembers what it did")

-- the load: the engine hands the task back with no steps at all
mock.reload()
mock.drop_objectives("nq." .. UH .. ".job")
mock.first_update()
core = xms_nq
local th2 = mock.task_by_id("nq." .. UH .. ".job")
check(th2 ~= nil and th2:get_objectives_cnt() == 2, "the steps were rebuilt from the declaration")
check(th2:get_objective(1):get_state() == task.completed, "the finished step came back finished")
check(th2:get_objective(2):is_visible(), "and the one the quest revealed is still visible")
check(th2:get_active_objective() == 2, "the PDA points at the first step still running")
if (failed > 0) then fail_dump() end

-- ============================================================================ (z6) an empty smart is no smart
-- The picker writes "" when nobody touched it. That is not a smart terrain named badly, it
-- is no smart terrain at all, and the place has to carry the spawn on its own.
section("(z6) spawn.squad: smart = \"\" is treated as unset, not as a smart called nothing")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.add_restrictor("mod_a.esc_fight", vector():set(60, 0, 60), true, 15)
-- the shape the editor writes for "spawn soldiers to kill in this restrictor"
mock.overrides["mod_a/blank.nqasset"] = [[return { nq = 1, id = "blank",
  tasks = { fight = { title = "Fight", type = "additional" } },
  nodes = {
	{ id = "start", kind = "trigger.start",
	  on_enter = { { kind = "task.give", params = { task = "fight" } } },
	  out = { next = "k" } },
	{ id = "k", kind = "objective.kill", params = { target = { spawn = {
	      section = "army_sim_squad_novice", smart = "",
	      place = { restrictor = "esc_fight" }, restrictor = "esc_fight", ref = "fight" } },
	      spot_task = "fight" },
	  on_exit = { { kind = "task.complete", params = { task = "fight" } } },
	  out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
qs = core.quest_state("mod_a.blank")
check(qs.refs.fight ~= nil, "the squad spawned with an empty smart and a place to stand in")
-- the nearest smart was borrowed to create them, but it is NOT where they belong: leashing
-- them to it would walk them straight out of the restrictor the author chose
sq_blank = mock.se[qs.refs.fight.id]
check(sq_blank ~= nil and (sq_blank.scripted_target == nil or sq_blank.scripted_target == ""),
	"a squad given a place is not leashed to a smart nobody named")
check(not mock.log_has("no smart terrain"), "and nothing complained about a missing smart")
-- a target the quest spawned is findable only through the task marker it re-points
sid = qs.refs.fight and qs.refs.fight.id
t6 = mock.task_by_id("nq.mod_a.blank.fight")
check(sid ~= nil and t6 ~= nil and t6:get_map_object_id() == sid,
	"objective.kill walked the task marker onto the squad it spawned")
check(t6:get_map_location() == "secondary_task_location", "an additional task keeps the secondary colour")
check(mock.spots[sid .. "|secondary_task_location"] == nil, "and no separate additive spot exists")
sq_fight = util_se_squad(sid)
for _, mid in ipairs(sq_fight) do mock.kill_member(mock.se[sid], mid, db.actor) end
mock.ticks(2)
check(core.quest_status("mod_a.blank") == "completed", "killing them finished the objective")
check(t6:get_map_location() == nil, "completing the task took the marker with it")
if (failed > 0) then fail_dump() end

-- ============================================================================ (z7) closing both
-- The shape an author writes by hand: the kill objective closes its own step AND the task in
-- the same on_exit, and the quest ends right after. The last step going out takes the task off
-- the "active task" slot, which is exactly when closing the task itself must still work.
section("(z7) objective.kill on_exit: the last step and the task both close")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.add_restrictor("mod_a.esc_fight2", vector():set(70, 0, 70), true, 15)
mock.overrides["mod_a/both.nqasset"] = [[return { nq = 1, id = "both",
	tasks = {
		travel = { title = "Пойди туда", type = "storyline",
			objectives = { { id = "go", title = "Приди на точку" }, { id = "fight", title = "Сражайся" } } },
	},
	nodes = {
		{ id = "start", kind = "trigger.start",
		  on_enter = { { kind = "task.give", params = { task = "travel" } },
		               { kind = "task.objective_complete", params = { task = "travel", objective = "go" } } },
		  out = { next = "k" } },
		{ id = "k", kind = "objective.kill", params = { target = { spawn = {
		      section = "army_sim_squad_novice",
		      place = { restrictor = "esc_fight2" }, restrictor = "esc_fight2", ref = "foes" } } },
		  on_exit = { { kind = "task.objective_complete", params = { task = "travel", objective = "fight" } },
		              { kind = "task.complete", params = { task = "travel" } } },
		  out = { done = "fin" } },
		{ id = "fin", kind = "flow.end", params = { status = "completed" } },
	},
} ]]
mock.first_update()
core = xms_nq
tb = mock.task_by_id("nq.mod_a.both.travel")
check(tb ~= nil and tb:get_objectives_cnt() == 2, "the task went in with both steps")
check(tb:get_objective(1):get_state() == task.completed, "the first step is already done")
sid2 = core.quest_state("mod_a.both").refs.foes and core.quest_state("mod_a.both").refs.foes.id
check(sid2 ~= nil, "the squad spawned")
for _, mid in ipairs(util_se_squad(sid2)) do mock.kill_member(mock.se[sid2], mid, db.actor) end
mock.ticks(3)
check(core.quest_state("mod_a.both").objectives.travel.fight == "completed", "the last step closed")
check(core.quest_state("mod_a.both").tasks.travel == "completed", "and the runtime recorded the task as completed")
check(tb:get_state() == task.completed, "the PDA task itself is completed, not left in progress")
check(mock.task_by_id2 == nil or true, "")
if (failed > 0) then fail_dump() end

-- ============================================================================ (z8) the mode heal race
-- A legacy save carries no mode manifest: quests initialize against an empty mode set, and
-- only then the game derives the real one (rev2, say) and publishes it. The heal calls
-- reload(); a module built for the ordinary game must drop out, its PDA task closing quietly.
section("(z8) modes healed after init: the ordinary-game quest leaves the rev2 playthrough")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/plain.nqasset"] = [[return { nq = 1, id = "plain",
	tasks = { job = { title = "Обычная работа", type = "additional" } },
	nodes = {
		{ id = "start", kind = "trigger.start", on_enter = { { kind = "task.give", params = { task = "job" } } }, out = { next = "w" } },
		{ id = "w", kind = "wait.when", cond = { { kind = "has_item", params = { section = "bread" } } }, out = { done = "fin" } },
		{ id = "fin", kind = "flow.end" },
	},
} ]]
mock.first_update()
core = xms_nq
check(core.quest_status("mod_a.plain") == "active", "with no modes known the quest activated")
check(mock.task_by_id("nq.mod_a.plain.job") ~= nil, "and its task went into the PDA")
-- the heal: the playthrough turns out to be a campaign the module was never built for
for _, m in ipairs(mock.opts.modules) do if (m.id == "mod_a") then m.applies = false end end
mock.news = {}
core.reload()
mock.ticks(2)
Q2 = core.quests()
check(Q2["mod_a.plain"] == nil, "after the heal the module no longer applies and the quest is not loaded")
t_gone = mock.task_by_id("nq.mod_a.plain.job")
check(t_gone == nil or t_gone:get_state() ~= task.in_progress, "its PDA task is closed, not left running")
noisy = false
for _, n in ipairs(mock.news or {}) do
	if (tostring(n.caption or ""):find("fail") or tostring(n.kind or "") == "fail") then noisy = true end
end
check(not noisy, "and it closed without a failure notification")
-- the module comes back (an ordinary-game save): the task is re-created from the declaration
for _, m in ipairs(mock.opts.modules) do if (m.id == "mod_a") then m.applies = nil end end
core.reload()
mock.ticks(2)
check(core.quest_status("mod_a.plain") == "active", "back in the ordinary game the quest record is picked up again")
if (failed > 0) then fail_dump() end

-- ============================================================================ (z8) fetch: items list
-- Several kinds at once: the node is done only when every line of the list is in the
-- inventory at the same time.
section("(z8) objective.fetch items: several sections, each with its own count")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/multi.nqasset"] = [[return { nq = 1, id = "multi", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "get" } },
	{ id = "get", kind = "objective.fetch",
	  params = { items = { { section = "bread", count = 2 }, { section = "medkit" } } },
	  out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
check(core.quest_state("mod_a.multi").tokens.get ~= nil, "the list form waits")
mock.add_item("bread", true)
mock.add_item("medkit", true)
mock.ticks(2)
check(core.quest_state("mod_a.multi").tokens.get ~= nil, "one bread of two is not enough")
mock.add_item("bread", true)
mock.ticks(2)
check(core.quest_status("mod_a.multi") == "completed", "both lines full = done")
if (failed > 0) then fail_dump() end

-- ============================================================================ (z9) fetch: spawn into a box
-- The node makes its own loot in a container and credits exactly those instances - the
-- same section from the floor never counts, a destroyed instance is recreated.
section("(z9) objective.fetch spawn{into}: only the created instances count")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/planted.nqasset"] = [[return { nq = 1, id = "planted",
  tasks = { bring = { title = "Bring the bread", type = "storyline" } },
  nodes = {
	{ id = "start", kind = "trigger.start",
	  on_enter = {
		{ kind = "spawn.object", params = { section = "inventory_box", place = { level = "l01_escape", pos = { 30, 0, 30 } }, ref = "qbox" } },
		{ kind = "task.give", params = { task = "bring" } },
	  },
	  out = { next = "get" } },
	{ id = "get", kind = "objective.fetch",
	  params = { section = "bread", count = 2, spawn = { into = { ref = "qbox" } }, spot_task = "bring" },
	  out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
UQ9 = "mod_a.planted"
qs = core.quest_state(UQ9)
box9 = qs.refs.qbox and qs.refs.qbox.id
check(box9 ~= nil, "the quest made its box")
tok9 = qs.tokens.get
check(tok9 ~= nil and tok9.w.spawned == true, "the node spawned its loot")
n9 = 0
for id, ri in pairs(tok9.w.ids) do
	n9 = n9 + 1
	check(mock.se[id] ~= nil and mock.se[id].parent_id == box9, "instance " .. tostring(id) .. " sits inside the box")
end
check(n9 == 2, "two instances were made")
t9 = mock.task_by_id("nq.mod_a.planted.bring")
check(t9 ~= nil and t9:get_map_object_id() == box9, "the task marker walked onto the box")
check(t9 ~= nil and t9:get_map_location() == "storyline_task_location", "and it kept the storyline colour")
-- the decoy: same section, never part of the plan
mock.add_item("bread", true)
mock.add_item("bread", true)
mock.ticks(2)
check(core.quest_state(UQ9).tokens.get ~= nil, "two breads from elsewhere do not finish it")
-- one instance is destroyed out of sight: a replacement appears in the same box
lost9 = nil
for id in pairs(tok9.w.ids) do lost9 = id break end
mock.se[lost9] = nil
mock.ticks(2)
tok9 = core.quest_state(UQ9).tokens.get
check(tok9.w.ids[lost9] == nil, "the destroyed instance left the plan")
n9b, repl9 = 0, nil
for id in pairs(tok9.w.ids) do
	n9b = n9b + 1
	if (mock.se[id] and mock.se[id].parent_id == box9) then repl9 = id end
end
check(n9b == 2 and repl9 ~= nil, "a replacement was made in the same box")
-- the save carries the plan
mock.reload()
mock.first_update()
core = xms_nq
tok9 = core.quest_state(UQ9).tokens.get
check(tok9 ~= nil and tok9.w.spawned == true, "the plan survived the save")
-- taking the actual instances finishes it
for id in pairs(tok9.w.ids) do mock.pick_up(mock.se[id], true) end
mock.ticks(2)
check(core.quest_status(UQ9) == "completed", "taking the planted instances completes the node")
if (failed > 0) then fail_dump() end

-- ============================================================================ (z10) fetch: stash selectors
-- Random stash by filters: fullness, radius in/out, and the author's fallbacks - nothing
-- inside the radius takes the nearest match anywhere, nothing outside takes the farthest.
section("(z10) objective.fetch spawn{stash}: filters, radii and their fallbacks")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
-- actor stands at the origin; three boxes: 10m empty, 50m full, 300m full
mock.move_actor(0, 0, 0)
box_a = mock.add_container("inventory_box", nil, false, vector():set(10, 0, 0))
box_b = mock.add_container("inventory_box", nil, false, vector():set(50, 0, 0))
mock.put_in_container(box_b, "bread")
box_c = mock.add_container("inventory_box", nil, false, vector():set(300, 0, 0))
mock.put_in_container(box_c, "bread")
mock.overrides["mod_a/st1.nqasset"] = [[return { nq = 1, id = "st1", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "get" } },
	{ id = "get", kind = "objective.fetch",
	  params = { section = "medkit", spawn = { stash = { state = "full", within = 100 } } },
	  out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.overrides["mod_a/st2.nqasset"] = [[return { nq = 1, id = "st2", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "get" } },
	{ id = "get", kind = "objective.fetch",
	  params = { section = "medkit", spawn = { stash = { pick = "nearest", beyond = 200 } } },
	  out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.overrides["mod_a/st3.nqasset"] = [[return { nq = 1, id = "st3", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "get" } },
	{ id = "get", kind = "objective.fetch",
	  params = { section = "medkit", spawn = { stash = { state = "empty", within = 5 } } },
	  out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
function host_of10(uid)
	local t = core.quest_state(uid).tokens.get
	for id in pairs(t.w.ids) do return mock.se[id] and mock.se[id].parent_id end
end
check(host_of10("mod_a.st1") == box_b.id, "state=full within=100 lands in the 50m full box")
check(host_of10("mod_a.st2") == box_c.id, "beyond=200 lands in the 300m box")
check(host_of10("mod_a.st3") == box_a.id, "within=5 has nothing - the fallback takes the NEAREST empty box")
if (failed > 0) then fail_dump() end

-- ============================================================================ (z11) fetch: corpses
-- Items into an existing corpse by distance, and a freshly made body that is put down the
-- moment it comes online, with the loot already inside.
section("(z11) objective.fetch spawn{corpse / new_corpse}")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.move_actor(0, 0, 0)
corpse_far = mock.add_corpse(vector():set(200, 0, 0))
corpse_near = mock.add_corpse(vector():set(20, 0, 0))
mock.overrides["mod_a/body.nqasset"] = [[return { nq = 1, id = "body", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "get" } },
	{ id = "get", kind = "objective.fetch",
	  params = { section = "bread", spawn = { corpse = { pick = "nearest" } } },
	  out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.overrides["mod_a/fresh.nqasset"] = [[return { nq = 1, id = "fresh", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "get" } },
	{ id = "get", kind = "objective.fetch",
	  params = { section = "medkit", spawn = { new_corpse = { section = "stalker", place = { level = "l01_escape", pos = { 40, 0, 40 } } } } },
	  out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
tok11 = core.quest_state("mod_a.body").tokens.get
got_host = nil
for id in pairs(tok11.w.ids) do got_host = mock.se[id] and mock.se[id].parent_id end
check(got_host == corpse_near.id, "the nearest corpse got the loot")
-- the fresh body: created alive, killed the moment a client object shows up
tokf = core.quest_state("mod_a.fresh").tokens.get
body_id = tokf.w.body
check(body_id ~= nil and mock.se[body_id] ~= nil, "a body was created")
check(mock.se[body_id]:alive() == true and tokf.w.kos[body_id] == true, "still alive offline, marked to be put down")
inside = nil
for id in pairs(tokf.w.ids) do inside = mock.se[id] and mock.se[id].parent_id end
check(inside == body_id, "the loot is already inside it")
-- it comes online: the mock grows a client object, the next poll kills it
go_b = mock.new_go("stalker")
mock.go[go_b._id] = nil
go_b._id = body_id
mock.go[body_id] = go_b
mock.ticks(2)
check(mock.se[body_id]:alive() == false, "put down once online")
check(core.quest_state("mod_a.fresh").tokens.get.w.kos[body_id] == nil, "and no longer pending")
if (failed > 0) then fail_dump() end

-- ============================================================================ (z12) spot_objective
-- The node re-points one STEP's marker, the override survives a save (steps are rebuilt
-- from the declaration on load), and a manual task.set_target takes the marker over.
section("(z12) spot_task + spot_objective: step marker, save, manual retarget wins")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
z12_zone = mock.add_restrictor("mod_a.esc_goal", vector():set(50, 0, 50), true, 5)
mock.overrides["mod_a/steps.nqasset"] = [[return { nq = 1, id = "steps",
  tasks = { walk = { title = "Walk", type = "storyline", target = { story = "esc_2_12_stalker_wolf" },
            objectives = { { id = "go", title = "Go there" }, { id = "back", title = "Come back" } } } },
  nodes = {
	{ id = "start", kind = "trigger.start",
	  on_enter = { { kind = "task.give", params = { task = "walk" } } },
	  out = { next = "r" } },
	{ id = "r", kind = "objective.reach",
	  params = { place = { restrictor = "esc_goal" }, spot_task = "walk", spot_objective = "go" },
	  out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
z12_qs = core.quest_state("mod_a.steps")
check(z12_qs and z12_qs.status == "active", "steps quest active")
z12_t = mock.task_by_id("nq.mod_a.steps.walk")
z12_o = z12_t and z12_t:get_objective(1)
check(z12_o ~= nil and z12_o:get_map_object_id() == z12_zone.id, "the STEP marker walked onto the zone")
check(z12_o:get_map_location() == "storyline_task_location", "with the task colour")
check(z12_t:get_map_object_id() == wolf:id(), "the task's own marker still points at Wolf")
-- the save: steps are rebuilt from the declaration, the override must win over it
mock.reload()
mock.first_update()
core = xms_nq
z12_t = mock.task_by_id("nq.mod_a.steps.walk")
z12_o = z12_t and z12_t:get_objective(1)
check(z12_o ~= nil and z12_o:get_map_object_id() == z12_zone.id, "the step override survived the load")
-- the author retargets by hand: the manual action owns the task marker again
xms_nq_task.set_target(core.make_ctx("mod_a.steps", nil), "walk", { story = "esc_2_12_stalker_wolf" })
check(core.quest_state("mod_a.steps").retg["walk"] == wolf:id(), "manual set_target says where the task's marker points")
if (failed > 0) then fail_dump() end

-- What the actions said of a task and of its steps is the record's: the steps the engine does not save come back with it,
-- and a second task.give does not take it back to the declaration.
section("(z12) what was said of a task outlives a second give and a load")
;(function()
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
local zone = mock.add_restrictor("mod_a.esc_goal", vector():set(50, 0, 50), true, 5)
mock.overrides["mod_a/said.nqasset"] = [[return { nq = 1, id = "said",
  tasks = { walk = { title = "Walk", target = { story = "esc_2_12_stalker_wolf" },
            objectives = { { id = "go", title = "Go there", target = { story = "esc_2_12_stalker_wolf" } },
                           { id = "back", title = "Come back" } } } },
  nodes = {
	{ id = "start", kind = "trigger.start",
	  on_enter = { { kind = "task.give", params = { task = "walk" } } },
	  out = { next = "hold" } },
	{ id = "hold", kind = "wait.timer", params = { duration = { seconds = 9000 } } },
} }]]
mock.first_update()
local uid, tid = "mod_a.said", "nq.mod_a.said.walk"
local tasks, ctx = xms_nq_task, xms_nq.make_ctx(uid, nil)
tasks.set_target(ctx, "walk", { restrictor = "esc_goal" })
tasks.set_text(ctx, "walk", "Another walk", nil)
tasks.set_objective_target(ctx, "walk", "go", nil)
tasks.set_objective_target(ctx, "walk", "back", { restrictor = "esc_goal" })
tasks.set_objective_text(ctx, "walk", "back", "Another way", nil)
tasks.give(ctx, "walk")
local t = mock.task_by_id(tid)
check(t:get_map_object_id() == zone.id and t:get_title() == "Another walk", "a second give leaves the task as it was made")

mock.reload()
mock.drop_objectives(tid)
mock.first_update()
t = mock.task_by_id(tid)
check(t:get_objective(1):get_map_object_id() == 65535, "a cleared marker of a step does not come back with a load")
check(t:get_objective(2):get_map_object_id() == zone.id, "a moved one stands where it was moved")
check(t:get_objective(2):get_title() == "Another way", "and so does its text")
check(t:get_objective(1):get_state() == task.in_progress, "and the steps run as they did")

-- the steps go with the task, and a game that ends the task by itself ends it for the quest
tasks, ctx = xms_nq_task, xms_nq.make_ctx(uid, nil)
tasks.objective_complete(ctx, "walk", "go")
db.actor:set_task_state(task.fail, tid)
check(tasks.state_of(uid, ctx.qs, "walk") == "failed", "a task the game failed is failed")
check(tasks.objective_state(ctx, "walk", "go") == "completed", "a step that was over stays as it was")
check(tasks.objective_state(ctx, "walk", "back") == "failed", "a step that ran failed along")
mock.reload()
mock.drop_objectives(tid)
mock.first_update()
check(db.actor:get_task(tid, true) == nil, "and a load does not give it again")
ctx = xms_nq.make_ctx(uid, nil)
check(xms_nq_task.objective_state(ctx, "walk", "back") == "failed", "nor forget how its steps ended")
end)()
if (failed > 0) then fail_dump() end

-- ============================================================================ (z13) spot_done
-- A node that borrowed a task's marker closes what it borrowed. On by default, so the bound
-- step ends when the thing its marker pointed at is done; spot_done = false hands the step
-- to a later node instead. And a step somebody already closed is not closed twice - the
-- second close would announce the same update to the player again.
section("(z13) spot_done: the bound step closes itself, false leaves it open")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.add_restrictor("esc_done_a", vector():set(0, 0, 0), true, 4)
mock.add_restrictor("esc_done_b", vector():set(80, 0, 80), true, 4)
mock.overrides["mod_a/sdone.nqasset"] = [[return { nq = 1, id = "sdone",
  tasks = { walk = { title = "Walk", type = "storyline",
            objectives = { { id = "go", title = "Go there" }, { id = "back", title = "Come back" } } } },
  nodes = {
	{ id = "start", kind = "trigger.start",
	  on_enter = { { kind = "task.give", params = { task = "walk" } } },
	  out = { next = "a" } },
	{ id = "a", kind = "objective.reach",
	  params = { place = { restrictor = "esc_done_a" }, spot_task = "walk", spot_objective = "go" },
	  out = { done = "b" } },
	{ id = "b", kind = "objective.reach",
	  params = { place = { restrictor = "esc_done_b" }, spot_task = "walk", spot_objective = "back", spot_done = false },
	  out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.move_actor(50, 0, 50)
mock.first_update()
core = xms_nq
mock.ticks(2)
z13_qs = core.quest_state("mod_a.sdone")
check(z13_qs ~= nil and z13_qs.status == "active", "sdone quest active")
check(z13_qs.objectives.walk == nil or z13_qs.objectives.walk.go == nil or z13_qs.objectives.walk.go == "active",
	"the bound step starts open")
mock.move_actor(1, 0, 1)
mock.ticks(2)
z13_qs = core.quest_state("mod_a.sdone")
check(z13_qs.objectives.walk and z13_qs.objectives.walk.go == "completed", "the bound step closed itself")
check(z13_qs.tokens.b ~= nil, "the next node took over")
check(z13_qs.tasks.walk == "active", "the task itself is untouched - only the step was bound")
mock.move_actor(80, 0, 80)
mock.ticks(2)
z13_qs = core.quest_state("mod_a.sdone")
check(core.quest_status("mod_a.sdone") == "completed", "the second node closed too")
check(z13_qs.objectives.walk.back ~= "completed", "spot_done = false left its step for somebody else")
if (failed > 0) then fail_dump() end

-- The whole task, not a step: no spot_objective means the marker - and the closing - belong
-- to the task itself. And the second node bound to a step that is already closed says nothing.
section("(z13) spot_done: task-level close, and no second announcement for a closed step")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.add_restrictor("esc_done_c", vector():set(0, 0, 0), true, 4)
mock.add_restrictor("esc_done_d", vector():set(80, 0, 80), true, 4)
mock.overrides["mod_a/sdone2.nqasset"] = [[return { nq = 1, id = "sdone2",
  tasks = { hunt = { title = "Hunt", type = "storyline",
            objectives = { { id = "one", title = "One" } } },
            plain = { title = "Plain", type = "storyline" } },
  nodes = {
	{ id = "start", kind = "trigger.start",
	  on_enter = { { kind = "task.give", params = { task = "hunt" } },
	               { kind = "task.give", params = { task = "plain" } } },
	  out = { next = "c" } },
	{ id = "c", kind = "objective.reach",
	  params = { place = { restrictor = "esc_done_c" }, spot_task = "hunt", spot_objective = "one" },
	  out = { done = "d" } },
	{ id = "d", kind = "objective.reach",
	  params = { place = { restrictor = "esc_done_d" }, spot_task = "hunt", spot_objective = "one" },
	  out = { done = "e" } },
	{ id = "e", kind = "objective.reach",
	  params = { place = { restrictor = "esc_done_c" }, spot_task = "plain" },
	  out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.move_actor(50, 0, 50)
mock.first_update()
core = xms_nq
-- count the closes themselves: news cannot be counted here, because moving a marker
-- announces "task updated" too and the second node moves it on the way in
z13_closes = 0
z13_orig = xms_nq_task.objective_complete
xms_nq_task.objective_complete = function(...)
	z13_closes = z13_closes + 1
	return z13_orig(...)
end
mock.ticks(2)
mock.move_actor(1, 0, 1)
mock.ticks(2)
z13_qs = core.quest_state("mod_a.sdone2")
check(z13_qs.objectives.hunt and z13_qs.objectives.hunt.one == "completed", "step closed by the first node")
check(z13_closes == 1, "closed exactly once")
mock.move_actor(80, 0, 80)
mock.ticks(2)
z13_qs = core.quest_state("mod_a.sdone2")
check(z13_qs.tokens.d == nil, "the second node bound to the same step ran and closed")
check(z13_closes == 1, "it did not close the step again - it was already closed")
xms_nq_task.objective_complete = z13_orig
mock.move_actor(1, 0, 1)
mock.ticks(2)
check(core.quest_state("mod_a.sdone2").tasks.plain == "completed", "spot_task with no step closes the whole task")
if (failed > 0) then fail_dump() end

-- ============================================================================ (z14) auto_complete
-- A task of steps is done when its steps are. Default on, so the last step closing completes
-- the task; auto_complete = false leaves it for the quest to close; a FAILED step never
-- satisfies the rule, so the task stays open and the author decides what a failure means.
section("(z14) auto_complete: the last step closes the task, false and a failure do not")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/ac.nqasset"] = [[return { nq = 1, id = "ac",
  tasks = {
	walk = { title = "Walk", type = "storyline",
	         objectives = { { id = "one", title = "One" }, { id = "two", title = "Two" } } },
	hand = { title = "Hand", type = "storyline", auto_complete = false,
	         objectives = { { id = "only", title = "Only" } } },
	luck = { title = "Luck", type = "storyline",
	         objectives = { { id = "good", title = "Good" }, { id = "bad", title = "Bad" } } },
	solo = { title = "Solo", type = "storyline",
	         objectives = { { id = "only", title = "Only" } } },
  },
  nodes = {
	{ id = "start", kind = "trigger.start",
	  on_enter = { { kind = "task.give", params = { task = "walk" } },
	               { kind = "task.give", params = { task = "hand" } },
	               { kind = "task.give", params = { task = "luck" } },
	               { kind = "task.give", params = { task = "solo" } } },
	  out = { next = "hold" } },
	{ id = "hold", kind = "wait.timer", params = { duration = { seconds = 9000 } } },
  } }]]
mock.first_update()
core = xms_nq
z14_ctx = core.make_ctx("mod_a.ac", nil)
z14_qs = core.quest_state("mod_a.ac")
check(z14_qs.tasks.walk == "active", "the multi-step task starts active")

-- one of two: not yet
xms_nq_task.objective_complete(z14_ctx, "walk", "one")
check(core.quest_state("mod_a.ac").tasks.walk == "active", "one step of two leaves the task open")
-- the last one closes it
xms_nq_task.objective_complete(z14_ctx, "walk", "two")
check(core.quest_state("mod_a.ac").tasks.walk == "completed", "the last step completed the task itself")

-- auto_complete = false: the only step closes, the task does not
xms_nq_task.objective_complete(z14_ctx, "hand", "only")
z14_qs = core.quest_state("mod_a.ac")
check(z14_qs.objectives.hand.only == "completed", "the step of the opted-out task closed")
check(z14_qs.tasks.hand == "active", "auto_complete = false left the task for the quest")

-- a failed step never satisfies "all completed"
xms_nq_task.objective_fail(z14_ctx, "luck", "bad")
xms_nq_task.objective_complete(z14_ctx, "luck", "good")
check(core.quest_state("mod_a.ac").tasks.luck == "active", "a failed step keeps the task open")
if (failed > 0) then fail_dump() end

-- Two toasts with the same title back to back read as a bug: the step that ends the task
-- keeps quiet, because the task's own "completed" notification is already on the way.
section("(z14) auto_complete: the closing step does not announce itself on top of the task")
z14_news = #mock.news
xms_nq_task.objective_complete(z14_ctx, "solo", "only")
check(core.quest_state("mod_a.ac").tasks.solo == "completed", "the single step closed the task")
check(#mock.news == z14_news + 1, "exactly one notification - the task's own, not the step's on top of it")
if (failed > 0) then fail_dump() end

-- A hand-written task.complete after the rule already closed the task must be a no-op,
-- not a warning about a PDA that lost nothing.
section("(z14) auto_complete: closing an already closed task is quiet")
z14_news = #mock.news
xms_nq_task.complete(z14_ctx, "walk")
check(core.quest_state("mod_a.ac").tasks.walk == "completed", "still completed")
check(#mock.news == z14_news, "the repeat close announced nothing")
if (failed > 0) then fail_dump() end

-- The load path writes the engine state directly (restore_objectives) instead of going
-- through objective_complete, so a save must not re-complete or re-announce anything.
section("(z14) auto_complete: a load does not re-announce the completed task")
mock.ticks(1)
z14_news = #mock.news
mock.reload()
mock.first_update()
core = xms_nq
check(core.quest_state("mod_a.ac").tasks.walk == "completed", "the task is still completed after the load")
check(#mock.news == z14_news, "the load announced nothing")
if (failed > 0) then fail_dump() end

-- ============================================================================ (z15) spawn v11
-- Every row of an item.spawn carries its own state: two rifles and a medkit in one list do
-- not share a condition. What the server entity can hold is written before it is registered
-- (condition, magazine, cartridge, upgrades); the one field with no server side - a
-- consumable's remaining doses - stays an online job.
-- Its own function: the main chunk sits at Lua's 200-local ceiling, so even a loop
-- variable up here would not compile. Everything below is local to z15_run.
do
local function z15_run()
section("(z15) item.spawn: per-row state on the server entity")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.move_actor(0, 0, 0)
local box = mock.add_container("inventory_box", "z15_box", false)
mock.overrides["mod_a/sp.nqasset"] = [[return { nq = 1, id = "sp", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "make" } },
	{ id = "make", kind = "flow.step", on_enter = {
		{ kind = "item.spawn", params = { where = { into = { story = "z15_box" } }, items = {
			{ section = "wpn_ak74", condition = 0.72, ammo = 30, ammo_kind = "ammo_5.45x39_ap",
			  upgrades = "up_firsta_ak74, up_seconc_ak74", ref = "prize_rifle" },
			{ section = "medkit", count = 2, condition = 0.4 },
			{ section = "ammo_5.45x39_ap", count = 3, ammo = 45 },
		} } },
	}, out = { next = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
local qs = core.quest_state("mod_a.sp")
check(qs ~= nil and qs.status == "completed", "the quest ran to its end")
local function kids_of(se, sect)
	local out = {}
	for _, cid in ipairs(se._children or {}) do
		local k = mock.se[cid]
		if (k and k._section == sect) then out[#out + 1] = k end
	end
	return out
end
local rifles, meds, ammo = kids_of(box, "wpn_ak74"), kids_of(box, "medkit"), kids_of(box, "ammo_5.45x39_ap")
check(#rifles == 1 and #meds == 2 and #ammo == 3, "one rifle, two medkits, three ammo boxes (" .. #rifles .. "/" .. #meds .. "/" .. #ammo .. ")")
local rifle = rifles[1]
check(rifle ~= nil and rifle.condition == 0.72, "the rifle carries its own condition")
check(meds[1] ~= nil and meds[1].condition == 0.4 and rifle.condition == 0.72, "the medkits did NOT inherit the rifle's condition")
check(rifle ~= nil and rifle.a_elapsed == 30, "the magazine is on the server entity, not deferred")
check(rifle ~= nil and rifle.ammo_type == 1, "ammo_kind resolved to its index in ammo_class (" .. tostring(rifle and rifle.ammo_type) .. ")")
check(rifle ~= nil and rifle:has_upgrade("up_firsta_ak74") and rifle:has_upgrade("up_seconc_ak74"), "both upgrades installed")
check(qs.jobs[rifle.id] == nil, "no online job is left for the rifle")
check(meds[1] ~= nil and meds[1].condition == 0.4 and meds[2].condition == 0.4, "both medkits of a count=2 row carry that row's condition")
local boxes_ok = true
for _, a in ipairs(ammo) do if (a.ammo_left ~= 45) then boxes_ok = false end end
check(boxes_ok, "every ammo box holds the rounds the row asked for")
check(qs.refs.prize_rifle ~= nil and qs.refs.prize_rifle.id == rifle.id, "the ref names its OWN row's object")
check(qs.refs.prize_rifle ~= nil and qs.refs.prize_rifle.section == "wpn_ak74", "and carries that row's section")
if (failed > 0) then fail_dump() end

-- the online-parent path: the client twin is built the moment the entity is registered, so
-- everything the row asked for has to be on it BEFORE that
section("(z15) an online host gets the state, not an empty twin")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
local live = mock.add_container("inventory_box", "z15_live", true)
mock.overrides["mod_a/on.nqasset"] = [[return { nq = 1, id = "on", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "make" } },
	{ id = "make", kind = "flow.step", on_enter = {
		{ kind = "item.spawn", params = { where = { into = { story = "z15_live" } },
		  items = { { section = "wpn_ak74", condition = 0.5, ammo = 10,
					  upgrades = "up_firsta_ak74", ref = "live_gun" } } } },
	}, out = { next = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
qs = core.quest_state("mod_a.on")
local gun_id = qs.refs.live_gun and qs.refs.live_gun.id
check(gun_id ~= nil and mock.se[gun_id] ~= nil, "the item exists under the live container")
check(#(mock.registered or {}) == 1, "it was registered exactly once (" .. #(mock.registered or {}) .. ")")
local snap = mock.client_snapshot and mock.client_snapshot[gun_id]
check(snap ~= nil, "a client twin was built for it")
check(snap ~= nil and snap.condition == 0.5, "the twin was built WITH the condition")
check(snap ~= nil and snap.a_elapsed == 10, "and with the loaded magazine")
check(snap ~= nil and snap.upgrades[1] == "up_firsta_ak74", "and with the upgrade")
check(mock.se[gun_id].parent_id == live.id, "and it really sits in the container")
if (failed > 0) then fail_dump() end

-- an offline host must not go near register(): that would destroy and respawn a live object
section("(z15) an offline host registers nothing twice")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.add_container("inventory_box", "z15_dark", false)
mock.overrides["mod_a/off.nqasset"] = [[return { nq = 1, id = "off", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "make" } },
	{ id = "make", kind = "flow.step", on_enter = {
		{ kind = "item.spawn", params = { where = { into = { story = "z15_dark" } },
		  items = { { section = "wpn_ak74", condition = 0.3, ref = "dark_gun" } } } },
	}, out = { next = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
qs = core.quest_state("mod_a.off")
check(#(mock.registered or {}) == 0, "no registration happened for an offline host")
local dark = qs.refs.dark_gun and mock.se[qs.refs.dark_gun.id]
check(dark ~= nil and dark.condition == 0.3, "the state is on the entity all the same")
if (failed > 0) then fail_dump() end

-- the gates: a field that means nothing for a section is skipped and said out loud
section("(z15) state that does not fit its section is skipped, loudly")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.move_actor(0, 0, 0)
mock.overrides["mod_a/gate.nqasset"] = [[return { nq = 1, id = "gate", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "make" } },
	{ id = "make", kind = "flow.step", on_enter = {
		{ kind = "item.spawn", params = { where = { place = { actor = true } }, items = {
			{ section = "medkit", ammo = 30 },
			{ section = "kerosene_5", ammo = 5 },
			{ section = "wpn_pm", ammo_kind = "ammo_5.45x39_ap" },
			{ section = "bread", upgrades = "up_firsta_ak74" },
		} } },
	}, out = { next = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.clear_log()
mock.first_update()
core = xms_nq
qs = core.quest_state("mod_a.gate")
check(mock.log_has("'medkit' takes no magazine"), "ammo on a medkit is refused and named")
check(mock.log_has("ammo_kind 'ammo_5.45x39_ap' is not in the ammo_class of wpn_pm"), "a foreign cartridge is named")
check(mock.log_has("does not belong to bread"), "a foreign upgrade is refused and named")
-- box_size alone would have sent this through create_ammo, which THROWs on a non-ammo class
check(mock.log_has("'kerosene_5' takes no magazine"), "a fuel carrying box_size is not treated as ammo")
local jobs = 0
for _ in pairs(qs.jobs or {}) do jobs = jobs + 1 end
check(jobs == 0, "nothing that was refused left a job behind (" .. jobs .. ")")
if (failed > 0) then fail_dump() end

-- a duplicate upgrade is a FATAL in the engine, which no pcall can catch: it must never
-- reach add_upgrade at all
section("(z15) a duplicate upgrade never reaches the engine")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.move_actor(0, 0, 0)
mock.overrides["mod_a/dup.nqasset"] = [[return { nq = 1, id = "dup", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "make" } },
	{ id = "make", kind = "flow.step", on_enter = {
		{ kind = "item.spawn", params = { where = { place = { actor = true } },
		  items = { { section = "wpn_ak74", upgrades = "up_firsta_ak74, up_firsta_ak74, up_firstc_ak74", ref = "dup_gun" } } } },
	}, out = { next = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.fatal = nil
mock.clear_log()
mock.first_update()
core = xms_nq
qs = core.quest_state("mod_a.dup")
check(mock.fatal == nil, "no duplicate ever reached add_upgrade")
check(mock.log_has("is listed twice"), "the duplicate was named")
local dgun = qs.refs.dup_gun and mock.se[qs.refs.dup_gun.id]
check(dgun ~= nil and #(dgun._upgrades or {}) == 2, "the two distinct upgrades installed (" .. tostring(dgun and #(dgun._upgrades or {})) .. ")")
check(dgun ~= nil and dgun:has_upgrade("up_firstc_ak74"), "including one reached through an element's effects")
if (failed > 0) then fail_dump() end

-- ceilings and the one-line spelling
section("(z15) ceilings, the one-line spelling and its own state")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.move_actor(0, 0, 0)
mock.overrides["mod_a/cap.nqasset"] = [[return { nq = 1, id = "cap", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "make" } },
	{ id = "make", kind = "flow.step", on_enter = {
		{ kind = "item.spawn", params = { section = "wpn_ak74", where = { place = { actor = true } },
		  condition = 0.9, ammo = 999, ref = "one_liner" } },
		{ kind = "item.spawn", params = { section = "ammo_9x18_fmj", count = 2,
		  where = { place = { actor = true } }, ammo = 999 } },
	}, out = { next = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
qs = core.quest_state("mod_a.cap")
local one = qs.refs.one_liner and mock.se[qs.refs.one_liner.id]
check(one ~= nil and one.condition == 0.9, "the one-line spelling carries its own state")
check(one ~= nil and one.a_elapsed == 30, "ammo over the magazine is clamped to it (" .. tostring(one and one.a_elapsed) .. ")")
local nboxes, box_ok = 0, true
for _, se in pairs(mock.se) do
	if (se._section == "ammo_9x18_fmj") then
		nboxes = nboxes + 1
		if (se.ammo_left ~= 30) then box_ok = false end
	end
end
check(nboxes == 2 and box_ok, "both boxes clamped to box_size (" .. nboxes .. ")")
if (failed > 0) then fail_dump() end

-- an unset magazine means a FULL one: a quest reward is not a broken gift
section("(z15) an unset magazine is a full magazine")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.move_actor(0, 0, 0)
mock.overrides["mod_a/full.nqasset"] = [[return { nq = 1, id = "full", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "make" } },
	{ id = "make", kind = "flow.step", on_enter = {
		{ kind = "item.spawn", params = { section = "wpn_ak74", where = { place = { actor = true } }, ref = "full_gun" } },
		{ kind = "item.spawn", params = { section = "wpn_pm", where = { place = { actor = true } }, ammo = 0, ref = "empty_gun" } },
	}, out = { next = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
qs = core.quest_state("mod_a.full")
local full_gun = qs.refs.full_gun and mock.se[qs.refs.full_gun.id]
local empty_gun = qs.refs.empty_gun and mock.se[qs.refs.empty_gun.id]
check(full_gun ~= nil and full_gun.a_elapsed == 30, "saying nothing loads the whole magazine (" .. tostring(full_gun and full_gun.a_elapsed) .. ")")
check(empty_gun ~= nil and empty_gun.a_elapsed == 0, "asking for 0 really does spawn it empty")
check(full_gun ~= nil and full_gun.condition == 1, "an unwritten condition arrives as the catalog default, a whole item")
if (failed > 0) then fail_dump() end

-- the loader is the last line: a typo in a row key must not silently do nothing
section("(z15) the loader refuses a bad row")
local function sp_codes(params)
	local q = xms_nq_load.load_asset("mod_x", "inline.nqasset",
		"return { nq = 1, id = \"x\", nodes = {\n" ..
		"{ id = \"s\", kind = \"trigger.start\", out = { next = \"e\" } },\n" ..
		"{ id = \"e\", kind = \"flow.end\", on_enter = { { kind = \"item.spawn\", params = " .. params .. " } } },\n} }")
	local set = {}
	for _, p in ipairs(q.problems) do set[p.code] = (set[p.code] or 0) + 1 end
	return set
end
local W = [[where = { place = { actor = true } }]]
check(sp_codes("{ " .. W .. ", items = { { section = \"bread\", conditon = 0.5 } } }").E006 == 1, "a misspelt row key is refused")
check(sp_codes("{ " .. W .. ", items = { { section = \"bread\", count = 2, ref = \"x\" } } }").E006 == 1, "a ref on a count=2 row is refused")
check(sp_codes("{ " .. W .. ", items = { { section = \"bread\", condition = 2 } } }").E006 == 1, "a condition over 1 is refused")
check(sp_codes("{ " .. W .. ", items = { { section = \"bread\", uses = 1 } } }").E006 == 1, "the retired uses key is refused as unknown")
check(sp_codes("{ " .. W .. ", items = { { section = \"bread\", condition = 0.5 } } }").E006 == nil, "a good row loads")
check(sp_codes("{ " .. W .. ", section = \"bread\", condition = 0.5 }").E006 == nil, "the one-line spelling with state loads")
-- objective.fetch shares the type and takes NO state: its rows say what to bring
local fq = xms_nq_load.load_asset("mod_x", "inline.nqasset",
	"return { nq = 1, id = \"x\", nodes = {\n" ..
	"{ id = \"s\", kind = \"trigger.start\", out = { next = \"g\" } },\n" ..
	"{ id = \"g\", kind = \"objective.fetch\", params = { items = { { section = \"bread\", condition = 0.5 } } }, out = { done = \"e\" } },\n" ..
	"{ id = \"e\", kind = \"flow.end\" },\n} }")
local fset = {}
for _, p in ipairs(fq.problems) do fset[p.code] = (fset[p.code] or 0) + 1 end
check(fset.E006 == 1, "state on a fetch row is refused - those rows are what the player brings")
if (failed > 0) then fail_dump() end
end
z15_run()
end

-- ============================================================================ (z16) give/take rows
-- item.give and item.take take the spawn list form: one section with a count, or `items`
-- rows typed by the kind's own row schema - a take row may say "all", a give row may not.
do
local function z16_run()
section("(z16) item.give / item.take walk their rows")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.move_actor(0, 0, 0)
mock.add_item("vodka") mock.add_item("vodka") mock.add_item("vodka")
mock.add_item("bread")
mock.overrides["mod_a/gt.nqasset"] = [[return { nq = 1, id = "gt", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "step" } },
	{ id = "step", kind = "flow.step", on_enter = {
		{ kind = "item.give", params = { items = { { section = "medkit", count = 2 }, { section = "bandage" } } } },
		{ kind = "item.take", params = { items = { { section = "vodka", count = "all" }, { section = "bread", count = 1 } } } },
		{ kind = "item.give", params = { section = "antirad", count = 3 } },
	}, out = { next = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
core = xms_nq
local qs = core.quest_state("mod_a.gt")
check(qs ~= nil and qs.status == "completed", "the quest ran to its end")
check(mock.count_items("medkit") == 2, "a give row with a count gave that many (" .. mock.count_items("medkit") .. ")")
check(mock.count_items("bandage") == 1, "a give row without a count gave one")
check(mock.count_items("vodka") == 0, "a take row saying all took every one (" .. mock.count_items("vodka") .. ")")
check(mock.count_items("bread") == 0, "a take row with a count took that many")
check(mock.count_items("antirad") == 3, "the one-line spelling still works beside the list")
if (failed > 0) then fail_dump() end

section("(z16) the loader types give/take rows by the kind's row schema")
local function act_codes(kind, params)
	local q = xms_nq_load.load_asset("mod_x", "inline.nqasset",
		"return { nq = 1, id = \"x\", nodes = {\n" ..
		"{ id = \"s\", kind = \"trigger.start\", out = { next = \"e\" } },\n" ..
		"{ id = \"e\", kind = \"flow.end\", on_enter = { { kind = \"" .. kind .. "\", params = " .. params .. " } } },\n} }")
	local set = {}
	for _, p in ipairs(q.problems) do set[p.code] = (set[p.code] or 0) + 1 end
	return set
end
check(act_codes("item.give", '{ items = { { section = "bread", count = 2 }, { section = "medkit" } } }').E006 == nil, "a plain give list loads")
check(act_codes("item.take", '{ items = { { section = "bread", count = "all" } } }').E006 == nil, "a take row may say all")
check(act_codes("item.give", '{ items = { { section = "bread", count = "all" } } }').E006 == 1, "a give row may not say all")
check(act_codes("item.take", '{ items = { { section = "bread", count = 0 } } }').E006 == 1, "a take row refuses a zero count")
check(act_codes("item.give", '{ items = { { section = "bread", condition = 0.5 } } }').E006 == 1, "state on a give row is refused - it is not a spawn")
check(act_codes("item.give", '{ items = { { section = "bread", cnt = 2 } } }').E006 == 1, "a misspelt row key is refused")
check(act_codes("item.give", '{ items = { { item = { story = "s" } } } }').E006 == 1, "a concrete object cannot be given - give creates")
check(act_codes("item.take", '{ items = { { section = "bread" }, { section = "bread", count = 2 } } }').E006 == 1, "a section listed twice is refused")
-- the two spellings are exclusive, for every kind that has them
check(act_codes("item.give", '{ section = "bread", items = { { section = "medkit" } } }').E022 == 1, "give: both spellings at once are refused")
check(act_codes("item.take", '{ }').E022 == 1, "take: neither spelling is refused")
check(act_codes("item.give", '{ count = 2, items = { { section = "medkit" } } }').E022 == 1, "give: a count beside the list belongs to no row")
check(act_codes("item.spawn", '{ where = { place = { actor = true } }, items = { { section = "medkit" } }, condition = 0.5 }').E022 == 1, "spawn: state beside the list belongs to no row")
check(act_codes("item.spawn", '{ where = { place = { actor = true } } }').E022 == 1, "spawn: neither spelling is refused")
check(act_codes("item.give", '{ section = "bread", count = 2 }').E022 == nil and act_codes("item.give", '{ section = "bread", count = 2 }').E006 == nil, "the one-line spelling is clean")
if (failed > 0) then fail_dump() end
end
z16_run()
end

-- ============================================================================ (z17) behaviour graphs
-- Its own function: the main chunk is already at Lua's 200-local ceiling, and
-- a nested one gets a budget of its own.
;(function()
-- A behaviour graph is its own asset (.behasset) on the same interpreter
-- (NQ_ARCHITECTURE par. 19): roles the caller binds, steps that hand generated
-- logic to the stock schemes, an instance that lives and dies on its own, and a
-- call with three exits - started, finished, aborted.
local UID_BEH, UID_CALL = "mod_b.beh_guards", "mod_b.beh_caller"
local UID_FETCH, UID_FETCH_CALL = "mod_b.beh_fetch", "mod_b.beh_fetch_caller"

local function instance_uid()
	local st = xms_nq.get_state()
	for uid in pairs((st and st.quests) or {}) do
		if (string.find(uid, "#", 1, true)) then return uid end
	end
	return nil
end

local function beh_paths()
	mock.add_path("qa_walk", { vector():set(0, 0, 0), vector():set(10, 0, 10) })
	mock.add_path("qa_look", { vector():set(11, 0, 11) })
	mock.add_path("qa_post", { vector():set(20, 0, 20) })
end

section("(z17) the extension says what a document is")
setup()
beh_paths()
mock.first_update()
do
	local Q = xms_nq.quests()
	local B = xms_nq.behaviours()
	check(Q[UID_BEH] == nil, "a .behasset is not in the quest registry")
	check(B[UID_BEH] ~= nil, "it is in the behaviour registry")
	check(Q[UID_CALL] ~= nil, "the .nqasset that runs it is a quest")
	check(B[UID_BEH] and B[UID_BEH].type == "behaviour", "and it knows what it is without a type key")
	check(B[UID_BEH] and B[UID_BEH].roles and B[UID_BEH].roles.guards
		and B[UID_BEH].roles.guards.many == true, "a role that takes a group says so")
	check(B[UID_FETCH] ~= nil, "a graph naming a ref it never creates still loads: the caller makes it")
	check(instance_uid() == nil, "nothing runs until a caller asks for it")
end

section("(z17) a type key is refused: a rename must not be able to lie")
do
	local src = 'return { nq = 1, type = "scenario", id = "liar", title = "x", nodes = { { id = "s", kind = "trigger.start" } } }'
	local q = xms_nq_load.load_asset("mod_b", "liar.nqasset", src, "quest")
	local said = false
	for _, p in ipairs(q.problems or {}) do
		if (p.code == "E006" and string.find(tostring(p.message), "extension", 1, true)) then said = true end
	end
	check(not q.valid and said, "type = ... is an error that names the extension")
	local b = xms_nq_load.load_asset("mod_b", "quiet.behasset",
		'return { beh = 1, id = "quiet", title = "x", roles = { a = { title = "A" } }, nodes = { { id = "s", kind = "trigger.start", out = { next = "g" } }, { id = "g", kind = "npc.release", params = { who = "a" } } } }',
		"behaviour")
	check(b.type == "behaviour", "the kind comes from the caller of load_asset - the file's extension")
end

section("(z17) a quest kind has no business in a behaviour graph, and the other way round")
do
	local b = xms_nq_load.load_asset("mod_b", "rich.behasset",
		'return { beh = 1, id = "rich", title = "x", roles = { a = { title = "A" } }, nodes = { { id = "s", kind = "trigger.start", on_enter = { { kind = "money.give", params = { amount = 5 } }, { kind = "npc.release", params = { who = "a" } } } } } }',
		"behaviour")
	local refused = false
	for _, p in ipairs(b.problems or {}) do
		if (p.code == "E007" and string.find(tostring(p.message), "money.give", 1, true)) then refused = true end
	end
	check(refused, "money.give is the player's: a behaviour graph may not carry it")
	local q = xms_nq_load.load_asset("mod_b", "walker.nqasset",
		'return { nq = 1, id = "walker", title = "x", nodes = { { id = "s", kind = "trigger.start", on_enter = { { kind = "npc.release", params = { who = "a" } } } } } }',
		"quest")
	local refused_q = false
	for _, p in ipairs(q.problems or {}) do
		if (p.code == "E007" and string.find(tostring(p.message), "npc.release", 1, true)) then refused_q = true end
	end
	check(refused_q, "npc.release addresses a role: a quest may not carry it")
end

section("(z17) behaviour.run binds the roles, starts an instance and leaves by `started` at once")
xms_nq_console.exec("activate " .. UID_CALL)
mock.ticks(2)
local beh_instance = instance_uid()
do
	check(beh_instance ~= nil, "an instance exists")
	local qs = beh_instance and xms_nq.quest_state(beh_instance)
	check(qs ~= nil and qs.behaviour == UID_BEH, "it knows which graph it is")
	check(qs and qs.owner and qs.owner.uid == UID_CALL, "and who started it")
	local leader = qs and qs.roles and qs.roles.leader
	check(leader and #leader.ids == 1, "the single role took exactly one NPC")
	check(leader and leader.ids[1] == wolf:id(), "the one the caller named by story id")
	local guards = qs and qs.roles and qs.roles.guards
	check(guards and #guards.ids == mock.squad_size,
		"the group role took the whole squad (" .. tostring(guards and #guards.ids) .. ")")
	check(xms_nq.get_var(UID_CALL, "started") == true, "`started` ran the caller on - the quest did not wait")
	check(xms_nq.get_var(UID_CALL, "after") ~= true, "while `finished` has not fired")
	check(xms_nq.quest_status(UID_CALL) == "active", "and the calling node is still waiting for its other exit")
end

section("(z17) a step reaches the NPC as generated logic, not as new AI")
do
	local rec = mock.applied[wolf:id()]
	check(rec ~= nil, "the leader was given something")
	check(rec and rec.scheme == "walker",
		"walking put it in the walker scheme (" .. tostring(rec and rec.scheme) .. ")")
	check(rec and string.find(rec.text, "path_walk = qa_walk", 1, true) ~= nil,
		"with the path the step named")
	check(rec and string.find(rec.text, "path_look = qa_look", 1, true) ~= nil,
		"and the second path to watch on the way")
	check(rec and string.find(rec.text, "def_state_moving = rush", 1, true) ~= nil,
		"move = run became the running state")
	check(rec and rec.gulag == "", "no gulag prefix: the paths are the author's own names")
	check(mock.patrol_point_calls == 0, "a drawn path needs nothing registered in the engine")
	local qs = xms_nq.quest_state(beh_instance)
	check(qs and qs.vars and qs.vars.stage == 1, "the graph is still on its first stage")
	check(instance_uid() ~= nil, "and the node waits for the leader to arrive")
end

section("(z17) arrival moves the graph on, and the natural end is `finished`")
do
	-- the walker is the game's; what the step waits for is the NPC being there
	wolf._pos = vector():set(10, 0, 10)
	mock.ticks(3)
	local rec = mock.applied[wolf:id()]
	check(rec and string.find(rec.text, "[camper@", 1, true) ~= nil,
		"holding wrote a camper section")
	check(rec and string.find(rec.text, "path_walk = qa_post", 1, true) ~= nil,
		"on the post the step named")
	check(rec and rec.scheme == "nil",
		"and the behaviour switched it off again on the way out (" .. tostring(rec and rec.scheme) .. ")")
	check(rec and string.find(rec.text, "radius = 15", 1, true) ~= nil, "with the radius it was given")
	check(instance_uid() == nil, "the instance is gone once its graph ends")
	check(xms_nq.quest_state(beh_instance) == nil, "and so is its state record")
	check(xms_nq.get_var(UID_CALL, "after") == true, "the caller left by `finished`")
	check(xms_nq.get_var(UID_CALL, "gave_up") ~= true, "and not by `aborted`: exactly one of the two fires")
	check(xms_nq.quest_status(UID_CALL) == "completed", "and the quest finished")
end

section("(z17) a cast that dies is `aborted`, not `finished`")
setup()
beh_paths()
mock.first_update()
do
	xms_nq_console.exec("activate " .. UID_CALL)
	mock.ticks(1)
	local uid = instance_uid()
	check(uid ~= nil, "an instance is running")
	local qs = uid and xms_nq.quest_state(uid)
	for _, r in pairs((qs and qs.roles) or {}) do
		for _, id in ipairs(r.ids or {}) do
			local se = mock.se[id]
			if (se) then se._alive = false end
			local go = db.storage[id] and db.storage[id].object
			if (go) then go._alive = false end
		end
	end
	mock.ticks(2)
	check(instance_uid() == nil, "the instance ended: nobody is left to drive")
	check(xms_nq.get_var(UID_CALL, "gave_up") == true, "the caller left by `aborted`")
	check(xms_nq.get_var(UID_CALL, "after") ~= true, "and `finished` stayed quiet")
end

section("(z17) a destination that is not there yet parks the step")
setup()
mock.first_update()
local fetch_instance
do
	xms_nq_console.exec("activate " .. UID_FETCH_CALL)
	mock.ticks(2)
	fetch_instance = instance_uid()
	check(fetch_instance ~= nil, "the errand runs")
	check(xms_nq.get_var(UID_FETCH_CALL, "started") == true, "`started` fired")
	local qs = xms_nq.quest_state(fetch_instance)
	check(mock.applied[wolf:id()] == nil, "the runner was given nothing: there is nowhere to go yet")
	check(qs and qs.pending and qs.pending[tostring(wolf:id())] ~= nil, "the step is parked in the instance state")
	check(mock.patrol_point_calls == 0, "and no path was registered for a place that does not exist")
end

section("(z17) the ref appears: the engine gets a one-point path and the stock walker walks it")
local case_box
do
	-- the CALLER makes the ref, the way spawn.object would - the behaviour graph never does
	case_box = mock.add_container("inventory_box", nil, true, vector():set(30, 0, 30))
	xms_nq.ref_set(xms_nq.quest_state(UID_FETCH_CALL), "case", { id = case_box.id })
	mock.ticks(2)
	local rec = mock.applied[wolf:id()]
	check(rec ~= nil and rec.scheme == "walker", "the parked step was applied the moment the ref resolved")
	local slot = rec and string.match(rec.text, "path_walk = (xms_rt_%d+)")
	check(slot ~= nil, "it walks a runtime path, not one anybody drew (" .. tostring(slot) .. ")")
	local pt = slot and mock.rt_points[slot]
	check(pt and pt[1] == 30 and pt[3] == 30, "registered where the caller's ref stands")
	local qs = xms_nq.quest_state(fetch_instance)
	check(qs and qs.applied and qs.applied[tostring(wolf:id())] ~= nil, "the instance remembers what the runner runs")
	check(qs and qs.pending and qs.pending[tostring(wolf:id())] == nil, "and nothing is parked any more")
end

section("(z17) the ref moves: its path moves with it and the runner is sent again")
do
	local rec0 = mock.applied[wolf:id()]
	local slot = rec0 and string.match(rec0.text, "path_walk = (xms_rt_%d+)")
	local applied_before = mock.apply_count
	case_box.position = vector():set(60, 0, 60)
	if (case_box._pos) then case_box._pos = vector():set(60, 0, 60) end
	mock.ticks(12, 300)
	local pt = slot and mock.rt_points[slot]
	check(pt and pt[1] == 60 and pt[3] == 60, "the same slot now stands where the ref went")
	check(mock.apply_count > applied_before, "and the walker was handed the step again")
	check(instance_uid() == fetch_instance, "the instance is the same one: nothing restarted")
end

section("(z17) a load in the middle of a step: the logic file and the path are back before the NPC")
do
	local st = db.storage[wolf:id()]
	local ini_name = st and st.ini_filename
	local rec = mock.applied[wolf:id()]
	local active = rec and rec.active
	check(type(ini_name) == "string" and string.sub(ini_name, 1, 1) == "*", "the NPC would be saved naming a generated file")
	-- a new Lua state and a reloaded level: both the file and the path are gone
	local seen_before_init
	mock.after_game_load = function()
		seen_before_init = { mock.npc_would_restore(ini_name, active) }
	end
	mock.reload()
	check(mock.npc_would_restore(ini_name, active) == nil, "right after the reload neither exists")
	-- an NPC the save holds online may spawn before the actor sends on_game_load
	xms_nq_behaviour.on_game_start()
	check(xr_logic.get_customdata_or_ini_file(wolf, ini_name) ~= nil,
		"an NPC spawning before on_game_load still finds its logic file")
	mock.first_update()
	mock.after_game_load = nil
	check(seen_before_init and seen_before_init[1] ~= nil,
		"on_game_load put both back BEFORE the first update (" .. tostring(seen_before_init and seen_before_init[2]) .. ")")
	mock.ticks(1)
	check(instance_uid() == fetch_instance, "and the instance itself came back with its state")
end

section("(z17) an NPC something else took back is taken again")
do
	local id = wolf:id()
	local before = mock.apply_count
	-- a smart terrain handing out jobs does exactly this
	db.storage[id].ini_filename = "*esc_smart_terrain_2_12"
	mock.ticks(2)
	check(mock.apply_count > before, "the instance noticed and re-applied its step")
	check(db.storage[id].ini_filename ~= "*esc_smart_terrain_2_12", "the runner runs the behaviour's logic again")
end

section("(z17) the ref goes away in the middle of the step: the graph moves on")
do
	xms_nq.ref_clear(xms_nq.quest_state(UID_FETCH_CALL), "case")
	mock.ticks(3)
	local node = xms_nq.quest_state(fetch_instance)
	check(node and node.tokens and node.tokens.go == nil, "npc.goto stopped waiting for something that is not coming back")
	check(instance_uid() == fetch_instance, "the instance lives on - only the step ended")
end

section("(z17) behaviour.stop is `aborted`, and gives the slots back")
do
	local qs = xms_nq.quest_state(fetch_instance)
	local slots = 0
	for _, step in pairs((qs and qs.steps) or {}) do if (step.path) then slots = slots + 1 end end
	check(slots > 0, "the instance holds runtime path slots")
	xms_nq.emit({ name = "signal", signal = "qa_stop_errand", module = "mod_b", quest = UID_FETCH_CALL })
	mock.ticks(3)
	check(instance_uid() == nil, "the instance is gone")
	check(xms_nq.get_var(UID_FETCH_CALL, "aborted") == true, "the caller left by `aborted`")
	check(xms_nq.get_var(UID_FETCH_CALL, "finished") ~= true, "not by `finished`")
	local rec = mock.applied[wolf:id()]
	check(rec and rec.scheme == "nil", "the runner was handed back to its own logic")
	local leftover = 0
	for _ in pairs(db.dynamic_ltx) do leftover = leftover + 1 end
	check(leftover == 0, "no generated logic file is kept for an instance that ended")
end

section("(z17) a place with no walkable cell near it parks instead of failing")
setup()
mock.first_update()
do
	mock.no_navmesh = true
	xms_nq_console.exec("activate " .. UID_FETCH_CALL)
	mock.ticks(1)
	local box = mock.add_container("inventory_box", nil, true, vector():set(5, 0, 5))
	xms_nq.ref_set(xms_nq.quest_state(UID_FETCH_CALL), "case", { id = box.id })
	mock.ticks(2)
	check(mock.applied[wolf:id()] == nil, "the engine refused the point, so nothing was applied")
	local uid = instance_uid()
	local qs = uid and xms_nq.quest_state(uid)
	check(qs and qs.pending and qs.pending[tostring(wolf:id())] ~= nil, "the step waits instead of erroring")
	mock.no_navmesh = false
	mock.ticks(2)
	check(mock.applied[wolf:id()] ~= nil, "and goes through once the place can be reached")
end

-- What the scheme "vehicle" would know by now of an NPC who runs the step he was given last.
local function vehicle_scheme(signals, done)
	local id = wolf:id()
	local storage = db.storage[id]
	storage.active_scheme = "vehicle"
	storage.vehicle = { section = mock.applied[id].active, signals = signals, done = done }
end

section("(z24) a driver gets in, drives and follows")
setup()
beh_paths()
mock.first_update()
do
	local UID_RIDE = "mod_b.beh_ride_caller"
	xms_nq_console.exec("activate " .. UID_RIDE)
	mock.ticks(2)
	check(instance_uid() ~= nil, "the ride runs")
	check(mock.applied[wolf:id()] == nil, "there is no vehicle yet: the driver was given nothing")

	local car = mock.add_container("inventory_box", nil, true, vector():set(30, 0, 30))
	xms_nq.ref_set(xms_nq.quest_state(UID_RIDE), "car", { id = car.id })
	mock.ticks(2)
	local rec = mock.applied[wolf:id()]
	check(rec and rec.scheme == "vehicle", "the vehicle is there: he goes to it")
	check(rec and string.match(rec.text, "vehicle_id = (%d+)") == tostring(car.id), "to that very one")
	check(rec and string.find(rec.text, "seat = driver", 1, true) ~= nil, "to its driver's seat")
	check(rec and string.find(rec.text, "path_", 1, true) == nil, "and nowhere else yet")

	local boarding = rec and rec.active
	vehicle_scheme({})
	mock.ticks(2)
	check(mock.applied[wolf:id()].active == boarding, "on his way to it he is given nothing new")
	vehicle_scheme({ seated = true })
	mock.ticks(2)
	rec = mock.applied[wolf:id()]
	check(string.find(rec.text, "path_drive = qa_post", 1, true) ~= nil, "in the seat he is told where to drive")
	check(string.find(rec.text, "speed = 40", 1, true) ~= nil, "and how fast")

	vehicle_scheme({ seated = true, arrived = true }, true)
	mock.ticks(2)
	rec = mock.applied[wolf:id()]
	check(string.find(rec.text, "follow = actor", 1, true) ~= nil, "there he is told to drive after the player")
	check(string.find(rec.text, "gap = 15", 1, true) ~= nil, "so far behind")
end

section("(z24) a driver without a seat leaves by `failed`")
setup()
beh_paths()
mock.first_update()
do
	local UID_RIDE = "mod_b.beh_ride_caller"
	xms_nq_console.exec("activate " .. UID_RIDE)
	mock.ticks(1)
	local car = mock.add_container("inventory_box", nil, true, vector():set(30, 0, 30))
	xms_nq.ref_set(xms_nq.quest_state(UID_RIDE), "car", { id = car.id })
	mock.ticks(2)
	vehicle_scheme({ no_vehicle = true })
	mock.ticks(2)
	check(instance_uid() == nil, "the graph took the pin it wired to its end")
	check(xms_nq.get_var(UID_RIDE, "aborted") == true, "and the caller hears of it")
end

section("(z24) a place that moves leads the driver along, and he is told nothing again")
setup()
beh_paths()
do
	local f = assert(io.open(FIXTURES .. "\\mod_b\\beh_ride.behasset", "rb"))
	local text, places = string.gsub(f:read("*a"), '{ path = "qa_post" }', '{ ref = "post" }')
	f:close()
	check(places == 1, "the ride of the fixture goes to a drawn path")
	mock.overrides["mod_b/beh_ride.behasset"] = text
	mock.first_update()

	local UID_RIDE = "mod_b.beh_ride_caller"
	xms_nq_console.exec("activate " .. UID_RIDE)
	mock.ticks(1)
	local caller = xms_nq.quest_state(UID_RIDE)
	local post = mock.add_container("inventory_box", nil, true, vector():set(90, 0, 90))
	xms_nq.ref_set(caller, "car", { id = mock.add_container("inventory_box", nil, true, vector():set(30, 0, 30)).id })
	xms_nq.ref_set(caller, "post", { id = post.id })
	mock.ticks(2)
	vehicle_scheme({ seated = true })
	mock.ticks(2)
	local rec = mock.applied[wolf:id()]
	local slot = rec and string.match(rec.text, "path_goal = (xms_rt_%d+)")
	check(slot and mock.rt_points[slot] and mock.rt_points[slot][1] == 90, "he drives to where the ref is")

	vehicle_scheme({ seated = true })
	local handed = mock.apply_count
	post.position = vector():set(150, 0, 90)
	if (post._pos) then post._pos = vector():set(150, 0, 90) end
	mock.ticks(12, 300)
	check(slot and mock.rt_points[slot][1] == 150, "the point of his path goes with it")
	check(mock.apply_count == handed, "and his logic is not begun again")
	vehicle_scheme({ seated = true, arrived = true }, true)
	mock.ticks(2)
	check(string.find(mock.applied[wolf:id()].text, "follow = actor", 1, true) ~= nil, "there he goes on with the graph")
end

-- The scheme "vehicle" itself, with vehicles made up of seats and people who sit in them. What leads him on his feet is
-- the engine's planner and no part of it.
local function seats_world()
	local world = { now = 0, vehicles = {} }
	local told = { path = true }
	local env = setmetatable({
		level = { object_by_id = function(id) return world.vehicles[id] end },
		seat_driver = { rests = 0, drives = 1, is_there = 2, no_way = 3, cannot_drive = 4 },
		stalker_ids = { property_script = 0 },
		time_global = function() return world.now end,
		LoadScheme = function() end,
		RegisterScriptCallback = function(_, on_update) world.on_update = on_update end,
		utils = {
			save_var = function(npc, name, value) db.storage[npc:id()].pstor[name] = value end,
			load_var = function(npc, name) return db.storage[npc:id()].pstor[name] end,
		},
	}, { __index = _G })
	env.class = function(name)
		env[name] = {}
		return function() end
	end
	setfenv(assert(loadfile(SCRIPTS .. "\\xr_vehicle.script")), env)()
	env.on_game_start()

	function world.vehicle(id, ...)
		local roles, sitters = { ... }, {}
		local object = { sitters = sitters }
		function object:id() return id end
		function object:position() return vector():set(id, 0, 0) end
		function object:seat_count() return #roles end
		function object:seat_role(index) return roles[index + 1] end
		function object:seat_occupant(index) return sitters[index] end
		function object:open_seat() return true end
		world.vehicles[id] = object
		return object
	end

	function world.person(id)
		local npc = { stops = 0 }
		db.storage[id] = { pstor = {} }
		function npc:id() return id end
		function npc:sit(object, index)
			if (self.object) then self.object.sitters[self.index] = nil end
			self.object, self.index, self.errand, self.state = object, index, nil, 0
			if (object) then object.sitters[index] = self end
			return true
		end
		function npc:get_attached_vehicle() return self.object end
		function npc:seat_index() return self.index end
		function npc:take_seat(object, index) return self:sit(object, index) end
		function npc:leave_seat() return self:sit(nil) end
		function npc:drive_stop() self.errand, self.stops = nil, self.stops + 1 return true end
		function npc:drive_along(path) self.errand, self.state = path, 1 return true end
		function npc:drive_state() return self.state end
		return npc
	end

	-- His logic turns to a section, or comes back to it with a save.
	function world.give(npc, section_name, keys, loading)
		local st = { section = section_name, signals = {}, seat = "any", crew = 0, speed = 0 }
		for key, value in pairs(keys) do st[key] = value end
		local storage = db.storage[npc:id()]
		storage.active_scheme, storage.vehicle = "vehicle", st
		setmetatable({ st = st }, { __index = env.action_vehicle }):activate_scheme(loading or false, npc)
		return st
	end

	function world.turns(count, ...)
		for _ = 1, count do
			world.now = world.now + 1000
			for _, npc in ipairs({ ... }) do world.on_update(npc, db.storage[npc:id()]) end
		end
	end
	return world
end

section("(z24) he is seated where he was told to sit and nowhere else")
setup()
do
	local world = seats_world()
	local old, new = world.vehicle(901, "driver", "passenger"), world.vehicle(902, "driver", "passenger")
	local npc, other = world.person(911), world.person(912)
	npc:sit(old, 0)
	local st = world.give(npc, "vehicle@new", { vehicle_id = 902, seat = "driver" })
	world.turns(1, npc)
	check(npc.object == old and not st.signals.seated, "in another vehicle he is not seated")
	world.turns(2, npc)
	check(npc.object == nil and not st.signals.seated, "he gets out of it")
	npc:sit(new, 1)
	world.turns(1, npc)
	check(npc.index == 0 and not st.signals.seated, "from another seat of the right one he moves to his own")
	world.turns(1, npc)
	check(st.signals.seated and not st.signals.no_vehicle, "there he is seated")

	npc:sit(new, 1)
	other:sit(new, 0)
	st = world.give(npc, "vehicle@taken", { vehicle_id = 902, seat = "driver" })
	world.turns(4, npc)
	check(npc.index == 1 and not (st.signals.seated or st.signals.no_vehicle), "a taken seat is waited for")
	world.turns(4, npc)
	check(st.signals.no_vehicle and not st.signals.seated, "and not for ever")
	other:sit(nil)
	world.turns(2, npc)
	check(npc.index == 0 and st.signals.seated, "once it is free he takes it")
end

section("(z24) who has set off waits for nobody again, and all aboard arrive with him")
setup()
do
	local world = seats_world()
	local car = world.vehicle(901, "driver", "passenger", "passenger")
	local driver, friend, late = world.person(911), world.person(912), world.person(913)
	local road = { path_drive = "qa_post", crew = 2 }
	driver:sit(car, 0)
	world.give(driver, "vehicle@road", road)
	world.turns(2, driver)
	check(driver.errand == nil, "he waits for his crew")
	friend:sit(car, 1)
	world.turns(1, driver)
	check(driver.errand == "qa_post", "with it he sets off")

	friend:sit(nil)
	driver.errand, driver.state = nil, 0
	world.give(driver, "vehicle@road", road, true)
	world.turns(1, driver)
	check(driver.errand == "qa_post", "after a load he drives on without who is gone")
	world.give(driver, "vehicle@road", road)
	world.turns(1, driver)
	check(driver.errand == "qa_post", "and so he does when he is given the same section again")

	friend:sit(car, 1)
	late:sit(car, 2)
	local his = world.give(friend, "vehicle@crew", {})
	local its = world.give(late, "vehicle@other", { vehicle_id = 902 })
	driver.state = 2
	world.turns(1, driver)
	check(his.done and his.signals.arrived, "who sits with him has arrived before his own turn comes")
	check(not (its.done or its.signals.arrived), "who is to sit elsewhere has not")
	world.give(driver, "vehicle@next", { path_drive = "qa_next" })
	world.turns(1, driver, friend)
	check(driver.errand == "qa_next" and his.done, "whatever the driver does next")

	world.give(driver, "vehicle@road", { path_drive = "qa_post", crew = 4 })
	world.turns(2, driver)
	check(driver.errand == nil, "the same way another time asks for the crew anew")
end

section("(z17) removing an NPC that is busy with something is safe")
setup()
beh_paths()
mock.first_update()
do
	xms_nq_console.exec("activate " .. UID_CALL)
	mock.ticks(1)
	local uid = instance_uid()
	check(uid ~= nil, "a behaviour is driving the leader")
	check(mock.applied[wolf:id()] ~= nil, "and a scheme is on it")

	-- exactly what a quest does when the player crosses the second trigger: the
	-- NPC is in the middle of a scheme, and may be talking to the player too
	mock.talk_open(wolf)
	local impl = xms_nq.kind_impl("npc.remove")
	check(impl ~= nil and impl.run ~= nil, "npc.remove has an implementation")
	local ok = pcall(impl.run, xms_nq.make_ctx(UID_CALL, "run"),
		{ npc = { story = "esc_2_12_stalker_wolf" } })
	check(ok, "removing it raises nothing")

	local after = xms_nq.quest_state(uid)
	local ids = (after and after.roles and after.roles.leader and after.roles.leader.ids) or {}
	check(#ids == 0, "the behaviour dropped it instead of driving a released object")
	check(mock.applied[wolf:id()] and mock.applied[wolf:id()].scheme == "nil",
		"and its scheme was switched off first (" ..
		tostring(mock.applied[wolf:id()] and mock.applied[wolf:id()].scheme) .. ")")
	check(mock.talking ~= true, "the talk it was in was ended")
end

section("(z17) an object a quest removes leaves the behaviour it was in")
setup()
beh_paths()
mock.first_update()
do
	xms_nq_console.exec("activate " .. UID_CALL)
	mock.ticks(1)
	local uid = instance_uid()
	check(uid ~= nil, "an instance is running")
	local qs = uid and xms_nq.quest_state(uid)
	local victim = qs and qs.roles and qs.roles.leader and qs.roles.leader.ids[1]
	check(victim ~= nil, "the leader is bound")
	if (victim) then
		-- what npc.remove does before it releases anything
		xms_nq_behaviour.forget_object(victim)
		local after = xms_nq.quest_state(uid)
		local ids = (after and after.roles and after.roles.leader and after.roles.leader.ids) or {}
		check(#ids == 0, "the role lost it")
		check(after == nil or after.held == nil or after.held[tostring(victim)] == nil,
			"and nothing holds it any more")
		check(after == nil or after.pending == nil or after.pending[tostring(victim)] == nil,
			"a parked step for it is dropped too")
		check(after == nil or after.applied == nil or after.applied[tostring(victim)] == nil,
			"and so is the record of what it was running")
	end
end
end)()

-- ============================================================================ (z18) spawn.npc
;(function()
-- One node, a list of NPCs: each row a CHARACTER of the module (the editor's asset)
-- or a spawn section, each with a ref of its own, and `unique` - on by default for a
-- character, asked for explicitly for a section - that takes every NPC of the same
-- kind out of the world first.
local UID = "mod_b.npc_spawner"

local function count_section(section)
	local n = 0
	for _, se in pairs(mock.se) do
		if (se._section == section) then n = n + 1 end
	end
	return n
end

local function ref_id(name)
	local qs = xms_nq.quest_state(UID)
	local r = qs and qs.refs and qs.refs[name]
	return r and r.id or nil
end

section("(z18) a row names a character of the module, and the engine gets its section")
setup()
mock.first_update()
xms_nq_console.exec("activate " .. UID)
mock.ticks(1)
do
	check(xms_nq.quests()[UID] ~= nil, "the quest loads: a ref a row creates counts as created (no E030)")
	check(count_section("mod_b_valera") == 1, "character = \"valera\" became the section <module>_<id> (" .. count_section("mod_b_valera") .. ")")
	check(count_section("sim_default_stalker_1") == 1, "and a row with a plain section spawned that section")
	local v, g = ref_id("valera"), ref_id("guard")
	check(v ~= nil and mock.se[v] and mock.se[v]._section == "mod_b_valera", "each row kept its own ref: valera")
	check(g ~= nil and mock.se[g] and mock.se[g]._section == "sim_default_stalker_1", "and guard")
	check(v ~= g, "two rows, two NPCs")
end

section("(z18) unique is on by default: a second Valera replaces the first")
do
	local first = ref_id("valera")
	xms_nq.emit({ name = "signal", signal = "qa_spawn_again", module = "mod_b", quest = UID })
	mock.ticks(2)
	check(count_section("mod_b_valera") == 1, "there is still exactly one in the world (" .. count_section("mod_b_valera") .. ")")
	local second = ref_id("valera_two")
	check(second ~= nil and second ~= first, "and it is the new one")
	check(mock.se[first] == nil, "the first was taken out")
	check(ref_id("valera") == nil, "and the ref that named it names nothing now - no dead id left behind")
	check(count_section("sim_default_stalker_1") == 1, "an NPC of another kind was not touched")
end

section("(z18) unique = false keeps them all, and the rows do not remove each other")
do
	xms_nq.emit({ name = "signal", signal = "qa_spawn_twin", module = "mod_b", quest = UID })
	mock.ticks(2)
	check(count_section("mod_b_valera") == 3, "one that was there plus two on purpose (" .. count_section("mod_b_valera") .. ")")
	local a, b = ref_id("twin_a"), ref_id("twin_b")
	check(a ~= nil and b ~= nil and a ~= b, "each twin has a ref of its own")
	local pa, pb = a and mock.se[a] and mock.se[a].position, b and mock.se[b] and mock.se[b].position
	check(pa and pb and (pa.x ~= pb.x or pa.z ~= pb.z), "and they were not created standing inside one another")
	check(ref_id("guard") == nil and count_section("sim_default_stalker_1") == 0, "a ref a row made is removable like any other")
end

section("(z18) a section is a kind: nobody of it is removed unless the row asks")
do
	xms_nq.emit({ name = "signal", signal = "qa_spawn_kind", module = "mod_b", quest = UID })
	mock.ticks(2)
	check(count_section("sim_default_stalker_2") == 2, "two spawns of one section, unique not written: both stay (" .. count_section("sim_default_stalker_2") .. ")")
	check(ref_id("kind_a") ~= nil and ref_id("kind_b") ~= nil, "and both refs still name somebody")
	xms_nq.emit({ name = "signal", signal = "qa_spawn_purge", module = "mod_b", quest = UID })
	mock.ticks(2)
	check(count_section("sim_default_stalker_2") == 1, "unique = true on a section row clears the kind first (" .. count_section("sim_default_stalker_2") .. ")")
	check(ref_id("kind_c") ~= nil and ref_id("kind_a") == nil and ref_id("kind_b") == nil, "only the new one is left, and only its ref")
	check(count_section("mod_b_valera") == 3, "the characters were none of its business")
end

section("(z18) a row that names both, or neither, is refused")
do
	local function load(rows)
		return xms_nq_load.load_asset("mod_b", "rows.nqasset",
			'return { nq = 1, id = "rows", title = "x", nodes = { { id = "s", kind = "trigger.start", on_enter = { { kind = "spawn.npc", params = { place = { smart = "a" }, npcs = ' .. rows .. ' } } } } } }',
			"quest")
	end
	check(load('{ { character = "valera" } }').valid, "a character alone is a row")
	check(load('{ { section = "stalker" } }').valid, "a section alone is a row")
	check(not load('{ { character = "valera", section = "stalker" } }').valid, "both at once is not")
	check(not load('{ { ref = "nobody" } }').valid, "neither is not")
	check(not load('{ { character = "valera", uniqe = true } }').valid, "a misspelt key is an error, not a silent no-op")
	check(not load('{ }').valid, "an empty list spawns nobody and says so")
end

section("(z18) a character of another module is reached by <module>.<id>")
do
	local impl = xms_nq.kind_impl("spawn.npc")
	local before = count_section("other.mod_boss")
	local ok, e = pcall(impl.run, xms_nq.make_ctx(UID, "start"),
		{ place = { smart = "esc_smart_terrain_2_12" }, npcs = { { character = "other.mod.boss", unique = false } } })
	check(ok, "it runs (" .. tostring(e) .. ")")
	check(count_section("other.mod_boss") == before + 1, "and the section is <other module>_<id>, dots of the module id and all")
end
end)()

-- ============================================================================ (z19) world rules and standing orders
-- The mode's world (XMS world rules) as quests see it - opening and closing ways,
-- the area, a rule changed for the rest of the game - and standing orders: what an
-- NPC does until it is told otherwise (NQ_ARCHITECTURE par. 20). An order is a step
-- that never ends and belongs to the NPC, so the checks follow it through the same
-- machinery a behaviour step goes through: a stock scheme, a runtime path, a load,
-- a graph that borrows the NPC and gives it back.
;(function()
game_object = game_object or { enemy = 0, neutral = 1, friend = 2 }
local CTX = { uid = "mod_b.order_giver", node_id = "n", qs = { refs = {} } }
local WOLF = { story = "esc_2_12_stalker_wolf" }

local function order_paths()
	mock.add_path("qa_walk", { vector():set(0, 0, 0), vector():set(10, 0, 10) })
	mock.add_path("qa_look", { vector():set(11, 0, 11) })
	mock.add_path("qa_post", { vector():set(20, 0, 20) })
end

local function order_rec(id)
	local st = xms_nq.get_state()
	return st and st.orders and st.orders[tostring(id)] or nil
end

section("(z19) world kinds talk to the engine's world and to nothing else")
setup()
mock.first_update()
do
	local calls = {}
	xms.world = {
		transition_lock = function(name, locked) calls[#calls + 1] = "lock:" .. name .. "=" .. tostring(locked) end,
		level_lock = function(lvl, locked) calls[#calls + 1] = "level:" .. lvl .. "=" .. tostring(locked) end,
		area_level = function(lvl, add) calls[#calls + 1] = "area:" .. lvl .. "=" .. tostring(add) end,
		set_rule = function(rule, v) calls[#calls + 1] = "rule:" .. rule .. "=" .. tostring(v) end,
		transition_open = function(name) return name == "open_one" end,
	}
	local W = xms_nq_world.kinds()
	W["world.transition"].run(CTX, { changer = "agr_to_garbage", open = false })
	W["world.transition"].run(CTX, { level = "l03_agroprom", open = true })
	W["world.area"].run(CTX, { level = "l03u_agr_underground", include = true })
	W["world.rule"].run(CTX, { rule = "random_stalkers", value = "keep" })
	W["world.rule"].run(CTX, { rule = "mutants", value = "default" })
	check(calls[1] == "lock:agr_to_garbage=true", "closing a changer locks it (" .. tostring(calls[1]) .. ")")
	check(calls[2] == "level:l03_agroprom=false", "opening a level opens every changer on it (" .. tostring(calls[2]) .. ")")
	check(calls[3] == "area:l03u_agr_underground=true", "a level joins the area")
	check(calls[4] == "rule:random_stalkers=1", "keep reaches the engine as 1")
	check(calls[5] == "rule:mutants=-1", "default clears the quest's word on a rule")
	check(W["transition_open"].test(CTX, { changer = "open_one" }) == true
		and W["transition_open"].test(CTX, { changer = "closed_one" }) == false, "transition_open asks the engine")
	check(not pcall(W["world.transition"].run, CTX, {}), "a transition node naming neither a changer nor a level is an error")
	xms.world = nil
	local ok, err = pcall(W["world.area"].run, CTX, { level = "x" })
	check(not ok and string.find(tostring(err), "world_api", 1, true) ~= nil, "an engine without world rules says so")
end

section("(z19) the life of the world: conditions ask xms.life, an order has the quest for its owner")
setup()
mock.first_update()
do
	local given, taken = {}, {}
	local asked
	local rows = {
		{ number = 7, kind = "place_taken", place = "esc_one", community = "stalker" },
		{ number = 6, kind = "told", told = "caravan_burnt", place = "esc_two" },
		{ number = 5, kind = "killed", place = "esc_one", who = "Somebody", who_serial = 40, whom = "Another", whom_serial = 41, seen = true },
	}
	xms.life = {
		now = function() return 36000 end,
		age = function(region) return region == "far" and 12 or 30.5 end,
		place = function(name) return name == "esc_one" and { name = name, owner = "stalker" } or nil end,
		person = function(who)
			if (type(who) == "table") then return who.serial == 41 and { serial = 41, community = "bandit" } or { serial = 40, gone = true } end
			return who == wolf:id() and { serial = 9, community = "stalker", calling = "leader", step = "veteran", place = "esc_one" } or nil
		end,
		incidents = function(filter) asked = filter return rows end,
		order = function(id, order) given[#given + 1] = { id = id, order = order } return true end,
		release = function(id, owner) taken[#taken + 1] = tostring(id) .. ":" .. owner return true end,
	}
	local W, C = xms_nq_world.kinds(), xms_nq_kinds.kinds()
	check(C["zone_age"].test(CTX, { from = 30 }) and not C["zone_age"].test(CTX, { from = 0, to = 30.5 })
		and not C["zone_age"].test(CTX, { from = 30, region = "far" }), "the age of the Zone and of a region")
	check(C["place_held_by"].test(CTX, { smart = "esc_one", community = "stalker" })
		and not C["place_held_by"].test(CTX, { smart = "esc_two", community = "stalker" }), "whose a terrain is")
	check(C["person_is"].test(CTX, { npc = WOLF, calling = "leader", smart = "esc_one" })
		and not C["person_is"].test(CTX, { npc = WOLF, calling = "leader", step = "novice" }), "a person is all that is asked")
	local incident = C["event.incident"].test
	check(incident(CTX, { what = "place_taken", smart = "esc_one", community = "stalker" }, { row = rows[1] }), "an incident at a place")
	check(incident(CTX, { told = "caravan_burnt" }, { row = rows[2] }) and not incident(CTX, { told = "caravan_burnt" }, { row = rows[1] }),
		"a kind a module told itself")
	check(incident(CTX, { community = "bandit", seen = true }, { row = rows[3] }) and not incident(CTX, { community = "dolg" }, { row = rows[3] }),
		"the community of either side")
	check(C["incident_happened"].test(CTX, { what = "killed", within = { game_hours = 2 } }) and asked.since == 28800
		and asked.kind == "killed", "what happened within a time is asked of the journal")

	local GOAL = "esc_smart_terrain_3_16"
	local squad = SIMBOARD:create_squad(mock.smarts[GOAL], "simulation_boar")
	CTX.qs.refs.patrol = { id = squad.id, kind = "squad" }
	W["squad.order"].run(CTX, { target = { ref = "patrol" }, smart = GOAL, hold = true })
	check(given[1] and given[1].id == squad.id and given[1].order.to == GOAL and given[1].order.owner == CTX.uid
		and CTX.qs.life_orders[squad.id] == true, "the order goes to the life with the quest for its owner")
	W["squad.order"].run(CTX, { target = { ref = "patrol" }, smart = GOAL, hold = true, duration = { game_hours = 1 } })
	check(given[2].order.ends == 39600 and CTX.qs.life_orders[squad.id] == false, "a term ends it by itself")
	W["squad.release"].run(CTX, { target = { ref = "patrol" } })
	check(taken[1] == squad.id .. ":" .. CTX.uid and CTX.qs.life_orders[squad.id] == nil, "and it is given back by its owner")
	CTX.qs.refs.patrol, CTX.qs.life_orders = nil, nil
	xms.life = nil
	check(not C["zone_age"].test(CTX, { from = 0 }), "without the life nothing is so")
end

section("(z19) order.guard: a post where the NPC stands, walked by the stock walker")
setup()
order_paths()
mock.first_update()
local B = xms_nq_behaviour.kinds()
do
	wolf._pos = vector():set(5, 0, 7)
	B["order.guard"].run(CTX, { who = WOLF, radius = 20 })
	local rec = mock.applied[wolf:id()]
	check(rec and rec.scheme == "walker", "no look path: it stands guard on a walker (" .. tostring(rec and rec.scheme) .. ")")
	local slot = rec and string.match(rec.text, "path_walk = (xms_rt_%d+)")
	check(slot ~= nil, "on a runtime path nobody drew")
	local pt = slot and mock.rt_points[slot]
	check(pt and pt[1] == 5 and pt[3] == 7, "registered where it stood")
	check(db.storage[wolf:id()].ini_filename == "*xms_ord_" .. wolf:id(), "it runs the order's own logic file")
	local o = order_rec(wolf:id())
	check(o and o.kind == "guard" and o.applied == true, "the order is in the state, applied")
end

section("(z19) a new order replaces the old one, and a look path digs the NPC in")
do
	B["order.guard"].run(CTX, { who = WOLF, place = { path = "qa_post" }, look = "qa_look", radius = 30 })
	local rec = mock.applied[wolf:id()]
	check(rec and rec.scheme == "camper", "a look path makes it a camper (" .. tostring(rec and rec.scheme) .. ")")
	check(rec and string.find(rec.text, "path_walk = qa_post", 1, true) ~= nil, "on the post the author drew")
	check(rec and string.find(rec.text, "radius = 30", 1, true) ~= nil, "with its radius")
	local o = order_rec(wolf:id())
	check(o and o.path == nil, "a drawn post needs no runtime path: the slot went back to the pool")
end

section("(z19) order.animpoint: a smart cover of the level, at a fire or not")
do
	se_smart_cover = { registered_smartcovers = { ["mod_b.qa_counter"] = {}, agr_kamp1 = {} } }
	B["order.animpoint"].run(CTX, { who = WOLF, cover = "qa_counter" })
	local rec = mock.applied[wolf:id()]
	check(rec and rec.scheme == "animpoint", "it takes the point on the animpoint scheme (" .. tostring(rec and rec.scheme) .. ")")
	check(rec and string.find(rec.text, "cover_name = mod_b.qa_counter", 1, true) and string.find(rec.text, "use_camp = false", 1, true),
		"the module's point by its scene name, and not a camp")
	B["order.animpoint"].run(CTX, { who = WOLF, cover = "agr_kamp1", camp = true, anims = "animpoint_sit_ass_eat_bread" })
	rec = mock.applied[wolf:id()]
	check(rec and string.find(rec.text, "use_camp = true", 1, true) and string.find(rec.text, "avail_animations = animpoint_sit_ass_eat_bread", 1, true),
		"a stock camp point, the animations narrowed")
	check(not pcall(B["order.animpoint"].run, CTX, { who = WOLF, cover = "nowhere" }), "a point the level does not have is an error")
	local o = order_rec(wolf:id())
	check(o and o.kind == "animpoint", "the order is in the state")
	se_smart_cover = nil
end

section("(z19) order.patrol along a route")
do
	B["order.patrol"].run(CTX, { who = WOLF, route = "qa_walk", move = "run" })
	local rec = mock.applied[wolf:id()]
	check(rec and rec.scheme == "walker" and string.find(rec.text, "path_walk = qa_walk", 1, true) ~= nil,
		"the walker walks the route")
	check(rec and string.find(rec.text, "def_state_moving = rush", 1, true) ~= nil, "move = run runs it")
	check(not pcall(B["order.patrol"].run, CTX, { who = WOLF, route = "no_such_path" }),
		"a route that does not exist is an error, not an NPC standing still")
end

section("(z19) order.patrol over an area: the NPC wanders from spot to spot and rests at each")
do
	B["order.patrol"].run(CTX, { who = WOLF, area = { pos = { 50, 0, 50 }, level = mock.level_name }, radius = 10 })
	local rec = mock.applied[wolf:id()]
	local slot = rec and string.match(rec.text, "path_walk = (xms_rt_%d+)")
	check(slot ~= nil, "a runtime path carries each leg")
	local pt = slot and mock.rt_points[slot]
	local function within(p) return p and math.sqrt((p[1] - 50) ^ 2 + (p[3] - 50) ^ 2) <= 10.001 end
	check(within(pt), "the first spot lies inside the area")
	local first = pt and { pt[1], pt[3] }
	-- it gets there, rests, and moves on to another spot
	wolf._pos = vector():set(pt[1], 0, pt[3])
	mock.ticks(4, 300)
	local p1 = mock.rt_points[slot]
	check(p1 and p1[1] == first[1] and p1[3] == first[2], "at the spot it rests first")
	mock.ticks(70, 300)
	local p2 = mock.rt_points[slot]
	check(within(p2) and not (p2[1] == first[1] and p2[3] == first[2]), "then it is sent on to another spot in the area")
	check(mock.applied[wolf:id()] and mock.applied[wolf:id()].scheme == "walker", "every leg is the stock walker's")
end

section("(z19) order.follow and order.attack")
do
	B["order.follow"].run(CTX, { who = WOLF, target = { actor = true }, distance = 5 })
	local rec = mock.applied[wolf:id()]
	check(rec and rec.scheme == "companion", "following is the companion scheme (" .. tostring(rec and rec.scheme) .. ")")
	check(rec and string.find(rec.text, "dist_max = 5", 1, true) ~= nil, "keeping the distance it was given")
	check(rec and string.find(rec.text, "target =", 1, true) == nil, "and the player is the default target")
	B["order.attack"].run(CTX, { who = WOLF, target = { actor = true } })
	check(wolf._relation == game_object.enemy and wolf._goodwill == -3000, "attacking the player makes it an enemy")
	check(order_rec(wolf:id()) and order_rec(wolf:id()).kind == "follow", "hostility is a relation: the standing order stays")
end

section("(z19) a behaviour graph outranks an order, and gives the NPC back to it")
setup()
order_paths()
mock.first_update()
do
	B = xms_nq_behaviour.kinds()
	B["order.patrol"].run(CTX, { who = WOLF, route = "qa_post" })
	check(mock.applied[wolf:id()] and string.find(mock.applied[wolf:id()].text, "qa_post", 1, true) ~= nil, "the order runs")
	xms_nq_console.exec("activate mod_b.beh_caller")
	mock.ticks(3)
	local rec = mock.applied[wolf:id()]
	check(rec and string.find(rec.text, "path_walk = qa_walk", 1, true) ~= nil, "the graph took the NPC")
	local handed = mock.apply_count
	mock.ticks(6)
	rec = mock.applied[wolf:id()]
	check(rec and string.find(rec.text, "path_walk = qa_walk", 1, true) ~= nil, "the graph keeps the NPC")
	check(mock.apply_count == handed, "and the order does not fight it for the NPC - nothing is handed over twice ("
		.. tostring(mock.apply_count - handed) .. " extra)")
	-- the graph plays out: it arrives, holds, the graph ends and lets go
	wolf._pos = vector():set(10, 0, 10)
	mock.ticks(8, 300)
	rec = mock.applied[wolf:id()]
	check(rec and rec.scheme == "walker" and string.find(rec.text, "path_walk = qa_post", 1, true) ~= nil,
		"once the graph is over the NPC is back on its order (" .. tostring(rec and rec.scheme) .. ")")
	check(db.storage[wolf:id()].ini_filename == "*xms_ord_" .. wolf:id(), "running the order's file again")
end

section("(z19) a load: the order's logic file and path are back before the NPC")
setup()
order_paths()
mock.first_update()
do
	B = xms_nq_behaviour.kinds()
	wolf._pos = vector():set(3, 0, 4)
	B["order.guard"].run(CTX, { who = WOLF })
	local name = db.storage[wolf:id()].ini_filename
	local active = mock.applied[wolf:id()] and mock.applied[wolf:id()].active
	local seen
	mock.after_game_load = function() seen = { mock.npc_would_restore(name, active) } end
	mock.reload()
	check(mock.npc_would_restore(name, active) == nil, "right after the reload neither the file nor the path exist")
	mock.first_update()
	mock.after_game_load = nil
	check(seen and seen[1] ~= nil, "on_game_load put both back before the NPC could ask (" .. tostring(seen and seen[2]) .. ")")
	mock.ticks(3)
	local o = order_rec(wolf:id())
	check(o and o.applied == true, "and the order is running, not parked")
end

section("(z19) order.clear gives the NPC back to what owned it")
do
	B = xms_nq_behaviour.kinds()
	B["order.clear"].run(CTX, { who = WOLF })
	check(order_rec(wolf:id()) == nil, "the order is gone from the state")
	local rec = mock.applied[wolf:id()]
	check(rec and rec.scheme == "nil", "and the NPC was switched off its logic (" .. tostring(rec and rec.scheme) .. ")")
end

section("(z19) a placed NPC's [xms_order] is adopted once")
setup()
order_paths()
mock.first_update()
do
	local placed = mock.add_npc("stalker_placed", "qa_placed", { community = "bandit", name = "Placed" })
	placed.spawn_ini = function()
		return create_ini_file("[xms_order]\norder = patrol\nroute = qa_walk\nhostile = true\n")
	end
	xms_nq_behaviour.adopt_npc(placed:id())
	local rec = mock.applied[placed:id()]
	check(rec and rec.scheme == "walker" and string.find(rec.text, "path_walk = qa_walk", 1, true) ~= nil,
		"the order its spawn carries runs")
	check(placed._relation == game_object.enemy, "hostile = true made it the player's enemy")
	local st = xms_nq.get_state()
	check(st.adopted and st.adopted[tostring(placed:id())] == true, "the adoption is remembered")
	xms_nq_behaviour.kinds()["order.clear"].run(CTX, { who = { story = "qa_placed" } })
	xms_nq_behaviour.adopt_npc(placed:id())
	check(order_rec(placed:id()) == nil, "an order a quest took away is not given back by the next spawn")
end

section("(z19) the vocabularies stay apart")
do
	local q = xms_nq_load.load_asset("mod_b", "orders.nqasset",
		'return { nq = 1, id = "orders", title = "x", nodes = { { id = "s", kind = "trigger.start", on_enter = { ' ..
		'{ kind = "order.guard", params = { who = { story = "esc_2_12_stalker_wolf" } } }, ' ..
		'{ kind = "order.patrol", params = { who = { story = "esc_2_12_stalker_wolf" }, route = "qa_walk" } }, ' ..
		'{ kind = "world.transition", params = { changer = "x", open = false } } } } } }', "quest")
	check(q.valid, "a quest may give orders and open or close ways")
	local b = xms_nq_load.load_asset("mod_b", "pat.behasset",
		'return { beh = 1, id = "pat", title = "x", roles = { a = { title = "A" } }, nodes = { { id = "s", kind = "trigger.start", on_enter = { ' ..
		'{ kind = "npc.patrol", params = { who = "a", route = "qa_walk" } } } } } }', "behaviour")
	check(b.valid, "a behaviour graph may patrol a role")
	local bad = xms_nq_load.load_asset("mod_b", "bad.behasset",
		'return { beh = 1, id = "bad", title = "x", roles = { a = { title = "A" } }, nodes = { { id = "s", kind = "trigger.start", on_enter = { ' ..
		'{ kind = "order.guard", params = { who = { story = "x" } } } } } } }', "behaviour")
	local refused = false
	for _, p in ipairs(bad.problems or {}) do
		if (p.code == "E007" and string.find(tostring(p.message), "order.guard", 1, true)) then refused = true end
	end
	check(refused, "an order is a quest's: a behaviour graph drives roles with steps instead")
end

section("(z19) npc.patrol: a role wanders an area inside a behaviour graph")
setup()
order_paths()
mock.first_update()
do
	local BK = xms_nq_behaviour.kinds()
	local ictx = { uid = "mod_b.pat#1", node_id = "p",
		qs = { roles = { a = { ids = { wolf:id() } } }, steps = {}, refs = {} } }
	BK["npc.patrol"].run(ictx, { who = "a", area = { pos = { 40, 0, 40 }, level = mock.level_name }, radius = 8 })
	local rec = mock.applied[wolf:id()]
	local slot = rec and string.match(rec.text, "path_walk = (xms_rt_%d+)")
	check(rec and rec.scheme == "walker" and slot ~= nil, "each member walks a runtime path of its own")
	local pt = slot and mock.rt_points[slot]
	check(pt and math.sqrt((pt[1] - 40) ^ 2 + (pt[3] - 40) ^ 2) <= 8.001, "to a spot inside the area")
	BK["npc.patrol"].run(ictx, { who = "a", route = "qa_walk" })
	rec = mock.applied[wolf:id()]
	check(rec and string.find(rec.text, "path_walk = qa_walk", 1, true) ~= nil, "or along the route it names")
end
end)()

-- A module's [start_kit] replaces what the new-game screen handed out. The screen's loadout is
-- given in on_game_load (ui_mm_faction_select), so mock.after_game_load plays that part.
section("(z20) start kit: the new-game screen's loadout becomes the module's kit")
do
	local options = {}
	axr_main = { config = {
		r_value = function(self, sec, key) return options[sec] and options[sec][key] end,
		w_value = function(self, sec, key, v) options[sec] = options[sec] or {} options[sec][key] = v end,
		save = function() end,
	} }
	local KIT = { { id = "mod_kit", root = FIXTURES .. "\\mod_kit" } }
	local function screen_loadout()
		for _, s in ipairs({ "device_pda", "bolt", "wpn_knife", "wpn_pm", "wpn_ak74", "ammo_9x18_fmj", "medkit", "bread" }) do
			mock.add_item(s)
		end
		db.actor:give_info_portion("perk_craft")
		db.actor:give_money(3000 - db.actor:money())
	end

	-- a new game: the screen left its faction for the game to read
	options.character_creation = { new_game_faction = "stalker" }
	setup({ modules = KIT })
	xms_world.on_game_start()
	mock.after_game_load = screen_loadout
	mock.first_update()
	check(mock.count_items("wpn_knife") == 1 and mock.count_items("medkit") == 1, "what the kit names stays - nothing is made twice")
	check(mock.count_items("bread") == 2, "only the shortfall is made: one bread kept, one given (" .. mock.count_items("bread") .. ")")
	check(mock.count_items("wpn_pm") == 0 and mock.count_items("wpn_ak74") == 0 and mock.count_items("ammo_9x18_fmj") == 0,
		"everything else the screen gave is taken")
	check(mock.count_items("device_pda") == 1 and mock.count_items("bolt") == 1, "the PDA and the bolt are never part of it")
	check(mock.count_items("no_such_item") == 0, "a section the game does not have is left out, not created")
	check(db.actor:money() == 1, "money is set exactly (" .. db.actor:money() .. ")")
	check(not db.actor:has_info("perk_craft"), "perks = false takes the screen's perks away")

	-- a loaded save: the faction is gone, the inventory is the player's
	options.character_creation = {}
	setup({ modules = KIT })
	xms_world.on_game_start()
	mock.after_game_load = screen_loadout
	mock.first_update()
	check(mock.count_items("wpn_pm") == 1 and db.actor:money() == 3000, "a loaded game keeps what it has")

	-- a new game in a mode whose module declares no kit: the screen decides
	options.character_creation = { new_game_faction = "stalker" }
	setup({ modules = { { id = "mod_b", root = FIXTURES .. "\\mod_b" } } })
	xms_world.on_game_start()
	mock.after_game_load = screen_loadout
	mock.first_update()
	check(mock.count_items("wpn_pm") == 1 and db.actor:money() == 3000, "no [start_kit]: the new-game screen's loadout stands")

	mock.after_game_load = nil
	axr_main = nil
end

-- ============================================================================ (z21) a character by its asset
-- { character = "id" } in any NPC reference names the module's own character, the one the
-- editor generates as "<module>_<id>": its section when a quest spawned it, its profile when
-- it was placed in a level. Online or not, alive before dead, one registry walk for all.
;(function()
section("(z21) { character = } names the module's own character wherever it is")
do
	setup()
	mock.first_update()
	local CTX = { uid = "mod_b.teller", node_id = "n", def = { module = "mod_b" }, qs = { refs = {} } }
	local util = xms_nq_util
	check(util.character_key(CTX, "valera") == "mod_b_valera", "a bare id belongs to the graph's module")
	check(util.character_key(CTX, "other.mod.boss") == "other.mod_boss", "<module>.<id> reaches another module, dots and all")

	local valera = mock.add_npc("mod_b_valera", nil, { community = "stalker", name = "Valera", profile = "mod_b_valera" })
	local placed = mock.add_npc("stalker", nil, { community = "stalker", name = "Guard", profile = "mod_b_guard" })
	check(util.npc_matches(CTX, { character = "valera" }, valera), "the dialog side: the partner is that character")
	check(not util.npc_matches(CTX, { character = "valera" }, wolf), "and Wolf is not")
	check(util.npc_matches(CTX, { character = "guard" }, placed), "a stalker placed in a level is his character by its profile")
	check(util.resolve_npc_go(CTX, { character = "valera" }) == valera, "resolved online to the game object")
	check(util.resolve_target_id(CTX, { character = "valera" }) == valera:id(), "and to its id as a target")
	check(util.npc_matches(CTX, { character = "valera" }, { id = valera:id(), section = "mod_b_valera" }),
		"a captured event record matches by its section")

	-- the player walked away: no game object, only the server's
	local vid = valera:id()
	db.storage[vid] = nil
	util.character_forget()
	check(util.ref_object_id(CTX, { character = "valera" }) == vid, "offline it is found in the registry")
	check(util.resolve_npc_se(CTX, { character = "valera" }) == mock.se[vid], "as a server object")

	-- a body and a living man of the same character: the living one answers
	local body_go, body_se = mock.add_npc("mod_b_valera", nil, { community = "stalker", profile = "mod_b_valera" })
	db.storage[body_go:id()] = nil
	body_se:kill()
	util.character_forget()
	check(util.ref_object_id(CTX, { character = "valera" }) == vid, "alive before dead")
	mock.se[vid]:kill()
	util.character_forget()
	local left = util.ref_object_id(CTX, { character = "valera" })
	check(left == vid or left == body_se.id, "only bodies left: one of them, not nothing")
	check(util.ref_object_id(CTX, { character = "nobody" }) == nil, "a character nobody spawned resolves to nothing")

	local function load(params_lua, kind)
		return xms_nq_load.load_asset("mod_b", "chr.nqasset",
			'return { nq = 1, id = "chr", title = "x", nodes = { { id = "s", kind = "trigger.start", out = { next = "a" } }, ' ..
			'{ id = "a", kind = "' .. kind .. '", params = ' .. params_lua .. ' } } }', "quest")
	end
	check(load('{ npc = { character = "valera" }, text = "hi" }', "dialog.topic").valid, "a topic on a character loads")
	check(load('{ target = { character = "valera" } }', "objective.kill").valid, "a kill objective on a character loads")
	check(not load('{ npc = { character = 5 }, text = "hi" }', "dialog.topic").valid, "a character that is no name is refused")
end
end)()

-- ============================================================================ (z22) a character's trade
-- A character the editor built as a trader names its own trade config in its spawn section
-- (xms_trade); xms_characters puts it in wherever the trade manager starts, because the logic
-- a module hands an NPC (an order, a behaviour step) never carries a trade line.
;(function()
section("(z22) a character's own trade config wins over whatever its logic asked for")
do
	setup()
	local seen = {}
	trade_manager = { trade_init = function(npc, cfg) seen[#seen + 1] = cfg end }
	xms_characters.on_game_start()
	xms_characters.on_game_start()
	local GENERIC = "misc\\trade\\trade_generic.ltx"
	local OWN = "misc\\trade\\mod_b\\trader.ltx"
	local trader = mock.add_npc("mod_b_trader", nil, { community = "stalker", profile = "mod_b_trader" })
	local placed = mock.add_npc("stalker", nil, { community = "stalker", profile = "mod_b_trader" })
	local plain = mock.add_npc("mod_b_plain", nil, { community = "stalker", profile = "mod_b_plain" })
	trade_manager.trade_init(trader, GENERIC)
	trade_manager.trade_init(placed, GENERIC)
	trade_manager.trade_init(plain, GENERIC)
	trade_manager.trade_init(plain, "misc\\trade\\trade_medic.ltx")
	check(#seen == 4, "the trade manager was wrapped once, a second on_game_start changed nothing (" .. #seen .. " calls)")
	check(seen[1] == OWN, "a spawned trader trades from its own config (" .. tostring(seen[1]) .. ")")
	check(seen[2] == OWN, "so does a stalker placed with the character's profile")
	check(seen[3] == GENERIC, "an NPC with no shop keeps what its logic asked for")
	check(seen[4] == "misc\\trade\\trade_medic.ltx", "and a logic that names a config keeps it")
	check(xms_characters.own_trade(plain) == nil, "own_trade answers nil for anybody without a shop")
	trade_manager = nil
end
end)()

-- ============================================================================ (z23) global variables
-- A module declares variables in its manifest ([vars]) that every graph of it shares: one
-- quest writes, another reads, a text shows one, a save keeps them, and a graph naming one
-- the module never declared does not load.
;(function()
section("(z23) global variables: declared in mod.ltx, shared by every quest of the module")
do
	local GMOD = { { id = "mod_g", root = FIXTURES .. "\\mod_globals" } }
	setup({ modules = GMOD })
	mock.first_update()
	mock.ticks(2)
	local core = xms_nq
	check(core.get_global("mod_g", "night") == 0, "a number takes its default (" .. tostring(core.get_global("mod_g", "night")) .. ")")
	check(core.get_global("mod_g", "seen") == false, "a bool takes its default")
	check(core.get_global("mod_g", "who") == "nobody", "a quoted string takes its default, quotes gone")
	check(core.get_global("mod_g", "note") == "plain", "a bare string stops where its comment starts")
	check(core.quests()["mod_g.writer"] ~= nil and core.quests()["mod_g.reader"] ~= nil, "the quests that name declared globals load")
	local _, _, invalid = core.quests()
	local bad
	for _, q in ipairs(invalid or {}) do if (q.id == "undeclared") then bad = q end end
	local e030 = false
	for _, pr in ipairs(bad and bad.problems or {}) do if (pr.code == "E030") then e030 = true end end
	check(bad ~= nil and e030, "a quest naming a global the module never declared is E030 and does not load")

	core.emit({ name = "signal", signal = "g_go", module = "mod_g", quest = "mod_g.writer" })
	mock.ticks(3)
	check(core.get_global("mod_g", "night") == 4, "global.set then global.add (" .. tostring(core.get_global("mod_g", "night")) .. ")")
	check(core.quest_state("mod_g.reader").vars.saw == true, "another quest's trigger saw the change")
	local ctx = core.make_ctx("mod_g.reader", "mark")
	check(xms_nq_util.format_text(ctx, "{global:night}/{global:mod_g.night}") == "4/4", "{global:name} and {global:module.name} in a text")
	check(xms_nq_util.format_text(ctx, "{global:who}") == xms_nq_util.to_cp1251("Сыч"), "a string global reaches the text in cp1251")

	-- a save and a load: the values stay, a default never overwrites one
	mock.reload()
	mock.first_update()
	mock.ticks(1)
	core = xms_nq
	check(core.get_global("mod_g", "night") == 4 and core.get_global("mod_g", "seen") == true, "the values survive a save and a load")
	check(core.get_global("mod_g", "who") == "Сыч", "strings too, byte for byte")
	local ok = pcall(xms_nq_console.exec, "globals mod_g")
	check(ok, "nq globals prints them")
end
end)()

-- ============================================================================ (z24) a place as a target
-- target_ref takes a place as well: a restrictor by name, or a point the task anchors a
-- space_restrictor on. The editor always offered both; the loader has to take them too.
;(function()
section("(z24) a restrictor or a point as the target of a task marker and a map spot")
do
	setup({ modules = { { id = "mod_places", root = FIXTURES .. "\\mod_places" } } })
	local za = mock.add_restrictor("zone_a", vector():set(1, 0, 1), true, 3)
	local zb = mock.add_restrictor("zone_b", vector():set(5, 0, 5), true, 3)
	mock.first_update()
	mock.ticks(3)
	local core = xms_nq
	check(core.quests()["mod_places.marks"] ~= nil, "a quest with place targets loads")
	local t = mock.task_by_id("nq.mod_places.marks.t")
	check(t ~= nil and t:get_map_object_id() == zb.id, "task.set_target put the marker on the restrictor (" ..
		tostring(t and t:get_map_object_id()) .. ")")
	check(mock.spots[za.id .. "|secondary_task_location"] ~= nil, "map.spot put a spot on a restrictor")
	core.emit({ name = "signal", signal = "to_point", module = "mod_places", quest = "mod_places.marks" })
	mock.ticks(3)
	local anchor = t and t:get_map_object_id()
	local se = anchor and mock.se[anchor]
	check(se ~= nil and se:section_name() == "space_restrictor" and anchor ~= za.id and anchor ~= zb.id,
		"a point target is anchored with a space_restrictor of its own")
end
end)()

-- ============================================================================ (z25) killing a character
-- objective.kill on { character = } resolves the module's own person when the node starts and
-- waits for that one to die - the loader always took the form, the kill has to run it too.
;(function()
section("(z25) objective.kill on a character waits for that person")
do
	setup({ modules = { { id = "mod_kill", root = FIXTURES .. "\\mod_kill" } } })
	local boss = mock.add_npc("mod_kill_boss", nil, { community = "stalker", profile = "mod_kill_boss" })
	mock.first_update()
	mock.ticks(3)
	local core = xms_nq
	check(core.quests()["mod_kill.hunt"] ~= nil, "the quest loads")
	check(core.tokens_of("mod_kill.hunt") and core.tokens_of("mod_kill.hunt").kill ~= nil, "the kill waits")
	check(core.tokens_of("mod_kill.hunt").kill.w.id == boss:id(), "on the character's object")
	boss:kill(db.actor)
	mock.ticks(3)
	check(core.quest_status("mod_kill.hunt") == "completed", "the death ends it (" .. tostring(core.quest_status("mod_kill.hunt")) .. ")")
end
end)()

-- ============================================================================ (z26) not a person
-- The engine logs an error with a whole stack for profile_name()/character_community() of
-- anything that is not an inventory owner and for alive() of what is not an entity - pcall
-- does not silence it. The walks over db.storage meet anomalies, boxes and physics objects.
;(function()
section("(z26) character data is never asked of what is not a person")
do
	setup()
	mock.first_update()
	local CTX = { uid = "mod_b.teller", node_id = "n", def = { module = "mod_b" }, qs = { refs = {} } }
	local util = xms_nq_util
	local asked = {}
	local mine = mock.new_go("zone_mine_field")
	mine.is_inventory_owner = function() return false end
	for _, m in ipairs({ "profile_name", "character_community", "character_name", "alive" }) do
		mine[m] = function() asked[#asked + 1] = m return nil end
	end
	db.storage[mine:id()] = { object = mine }
	local valera = mock.add_npc("mod_b_valera", nil, { community = "stalker", profile = "mod_b_valera" })
	valera.is_inventory_owner = function() return true end
	util.character_forget()
	check(util.character_id(CTX, "valera") == valera:id(), "the character is found online")
	check(util.character_id(CTX, "guard") == nil, "a character that is not there is not")
	check(util.resolve_npc_go(CTX, { profile = "nobody" }) == nil and util.resolve_npc_go(CTX, { community = "monolith" }) == nil,
		"profile and community lookups walk past it")
	check(util.go_profile(mine) == nil and util.go_community(mine) == nil, "its profile and community read as none")
	check(util.go_name(mine) ~= nil, "its name still reads")
	check(#asked == 0, "and it was never asked (" .. table.concat(asked, ", ") .. ")")
	check(util.go_profile(valera) == "mod_b_valera", "an inventory owner is asked as before")
	db.storage[mine:id()] = nil
end
end)()

-- ============================================================================ (z27) the faction start jump
-- ui_mm_faction_select asks for its start jump on every update until the level changes. After a
-- module's Player Start the engine drops it, and the request must not come back every frame.
;(function()
section("(z27) the faction start jump is asked once where the game already stands")
do
	setup()
	local calls = 0
	ChangeLevel = function() calls = calls + 1 end
	xms_world.on_game_start()
	local jump, other = loadstring("return function(n) for i = 1, n do ChangeLevel(1, 2, 3, 4) end end,\n" ..
		"function() ChangeLevel(5, 6, 7, 8) end", "@gamedata\\scripts\\ui_mm_faction_select.script")()
	local elsewhere = loadstring("return function() ChangeLevel(1, 2, 3, 4) end", "@gamedata\\scripts\\fast_travel.script")()
	mock.level_name = "l03_agroprom"
	jump(1)
	check(calls == 1, "the first request goes to the engine")
	jump(5)
	check(calls == 1, "refused once, the same request is asked no more (" .. calls .. ")")
	other()
	check(calls == 2, "another function of that script still goes")
	elsewhere()
	check(calls == 3, "a jump of any other script still goes")
	local src = "@gamedata\\scripts\\ui_mm_faction_select.script"
	check(not xms_world.faction_jump_held(src, 99, "fake_start") and not xms_world.faction_jump_held(src, 99, "fake_start"),
		"on fake_start the jump is the way into the game: never held")

	-- a module's Player Start stands: the jump never reaches the engine, whatever the frame order
	local world_was = xms.world
	xms.world = { describe = function() return "\n  area: l03_agroprom\n  start: l03_agroprom (module mod_b)" end }
	local fresh = loadstring("return function() ChangeLevel(1, 2, 3, 4) end",
		"@gamedata\\scripts\\mods\\ui_mm_faction_select.script")()
	fresh()
	check(calls == 3, "a module's start stands: even the first request is held (" .. calls .. ")")
	check(not xms_world.faction_jump_held(src, 99, "fake_start", function() return true end), "and still nothing on fake_start")
	xms.world = world_was
	ChangeLevel = nil
end
end)()

-- ============================================================================ (z28) trade.restock
-- A night that begins restocks the hub's traders: the resupply clock the trade manager keeps
-- per NPC is cleared, so the next trade rolls the stock anew.
;(function()
section("(z28) trade.restock clears the trader's resupply clock")
do
	setup()
	local CTX = { uid = "mod_b.teller", node_id = "n", def = { module = "mod_b" }, qs = { refs = {} } }
	local W = xms_nq_world.kinds()
	local trader = mock.add_npc("mod_b_trader", nil, { community = "stalker", profile = "mod_b_trader" })
	local key = tostring(trader:id()) .. "_resupply_time"
	mock.ctimes[key] = "yesterday"
	mock.ctimes["other_resupply_time"] = "yesterday"
	W["trade.restock"].run(CTX, { who = { character = "trader" } })
	check(mock.ctimes[key] == nil, "the trader's clock is gone: the next trade restocks")
	check(mock.ctimes["other_resupply_time"] == "yesterday", "nobody else's clock is touched")
	local before = mock.log_count("trade.restock: npc not found")
	W["trade.restock"].run(CTX, { who = { character = "nobody" } })
	check(mock.log_count("trade.restock: npc not found") == before + 1, "an NPC that is not in the world is a warning, not an error")
end
end)()

-- ============================================================================ (z29) disabled nodes
-- A disabled node stays in the graph and is passed through: it runs no action and no wait and
-- leaves by its way on (the kind's first output in catalog order that is not a failure); a
-- disabled trigger never fires and keeps no quest alive; one with no way on ends its branch. The
-- loader ignores what only an editor keeps: the top-level canvas, a node's pos and collapsed.
;(function()
section("(z29) disabled nodes: passed through, a disabled trigger never fires, canvas and collapsed ignored")
do
	setup()
	for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
		mock.deleted["mod_a/" .. f .. ".nqasset"] = true
	end
	mock.overrides["mod_a/dis_action.nqasset"] = [[return { nq = 1, id = "dis_action", vars = { a = 0, b = 0 },
		canvas = { flow = "right", wires = { style = "circuit", thickness = 3 },
			frames = { { title = "Intro", tone = 3, x = 0, y = 0, w = 400, h = 200 } },
			routes = { ["a.next>b"] = { { 10, -20 }, { 30, 40 } } }, bookmarks = { { name = "Start", node = "s" } } },
		nodes = {
		{ id = "s", kind = "trigger.start", out = { next = "a" }, pos = { 0, 0 } },
		{ id = "a", kind = "flow.step", disabled = true, collapsed = true, pos = { 240, 0 },
			on_enter = { { kind = "var.add", params = { name = "a", delta = 1 } } }, on_exit = { { kind = "var.add", params = { name = "a", delta = 1 } } }, out = { next = "b" } },
		{ id = "b", kind = "flow.step", collapsed = false, on_enter = { { kind = "var.add", params = { name = "b", delta = 1 } } } },
	} }]]
	mock.overrides["mod_a/dis_wait.nqasset"] = [[return { nq = 1, id = "dis_wait", vars = { b = 0 }, nodes = {
		{ id = "s", kind = "trigger.start", out = { next = "w" } },
		{ id = "w", kind = "wait.timer", disabled = true, params = { duration = { game_minutes = 600 } }, out = { done = "b" } },
		{ id = "b", kind = "flow.step", on_enter = { { kind = "var.add", params = { name = "b", delta = 1 } } }, out = { next = "w2" } },
		{ id = "w2", kind = "wait.when", disabled = true, cond = { { kind = "has_item", params = { section = "bread" } } }, out = { timeout = "f", done = "e" } },
		{ id = "f", kind = "flow.step", on_enter = { { kind = "var.add", params = { name = "b", delta = 100 } } } },
		{ id = "e", kind = "flow.end" },
	} }]]
	mock.overrides["mod_a/dis_trigger.nqasset"] = [[return { nq = 1, id = "dis_trigger", vars = { n = 0, m = 0 }, nodes = {
		{ id = "t", kind = "trigger.start", disabled = true, out = { next = "x" } },
		{ id = "x", kind = "flow.step", on_enter = { { kind = "var.add", params = { name = "n", delta = 1 } } } },
		{ id = "t2", kind = "trigger.when", disabled = true, cond = { { kind = "event.signal", params = { name = "go" } } }, out = { next = "y" } },
		{ id = "y", kind = "flow.step", on_enter = { { kind = "var.add", params = { name = "n", delta = 1 } } } },
		{ id = "t3", kind = "trigger.start", out = { next = "z" } },
		{ id = "z", kind = "flow.step", on_enter = { { kind = "var.add", params = { name = "m", delta = 1 } } } },
	} }]]
	mock.overrides["mod_a/dis_branch.nqasset"] = [[return { nq = 1, id = "dis_branch", vars = { k = 0 }, nodes = {
		{ id = "s", kind = "trigger.start", out = { next = { "l", "r" } } },
		{ id = "l", kind = "flow.step", out = { next = "cut" } },
		{ id = "cut", kind = "flow.end", disabled = true, params = { status = "failed" } },
		{ id = "r", kind = "flow.step", out = { next = "br" } },
		{ id = "br", kind = "flow.branch", disabled = true, params = { cases = { { name = "first", cond = { { kind = "chance", params = { percent = 0 } } } } } },
			out = { first = "k1", ["else"] = "k2" } },
		{ id = "k1", kind = "flow.step", on_enter = { { kind = "var.add", params = { name = "k", delta = 1 } } }, out = { next = "w" } },
		{ id = "k2", kind = "flow.step", on_enter = { { kind = "var.add", params = { name = "k", delta = 10 } } } },
		{ id = "w", kind = "wait.when", cond = { { kind = "has_item", params = { section = "bread" } } }, out = { done = "e" } },
		{ id = "e", kind = "flow.end" },
	} }]]
	mock.first_update()
	core = xms_nq
	mock.ticks(3)
	local function V(id, v) local q = core.quest_state("mod_a." .. id) return q and q.vars[v] end
	local function errors_of(uid)
		local n = 0
		for _, p in ipairs(core.quest_def(uid).problems or {}) do
			if (string.sub(p.code, 1, 1) == "E") then n = n + 1 end
		end
		return n
	end
	-- the loader: what only an editor keeps changes nothing
	local da = core.quest_def("mod_a.dis_action")
	check(da ~= nil and da.valid ~= false and errors_of("mod_a.dis_action") == 0, "canvas, pos and collapsed load without a problem")
	check(da and da.node_by_id.a.disabled == true and da.node_by_id.a.pass == "next", "disabled read, its way on is next")
	check(da and da.node_by_id.b.disabled == nil, "a node without disabled is not disabled")
	-- an action node
	check(V("dis_action", "a") == 0, "a disabled node runs neither its on_enter nor its on_exit")
	check(V("dis_action", "b") == 1, "the node after it ran")
	check(core.quest_status("mod_a.dis_action") == "completed", "the quest went on to its end")
	check(core.quest_state("mod_a.dis_action").done.a == nil, "a node passed through is not done")
	-- a wait
	local qw = core.quest_state("mod_a.dis_wait")
	check(qw.tokens.w == nil and qw.tokens.w2 == nil, "a disabled wait holds no token")
	check(V("dis_wait", "b") == 1, "a disabled wait leaves at once by done, never by timeout")
	check(core.quest_status("mod_a.dis_wait") == "completed", "and the quest reached its end")
	-- a trigger
	check(V("dis_trigger", "n") == 0, "a disabled trigger.start never fires")
	core.emit({ name = "signal", signal = "go", module = "mod_a" })
	mock.ticks(2)
	check(V("dis_trigger", "n") == 0, "a disabled trigger.when never fires on its event")
	check(V("dis_trigger", "m") == 1, "the enabled trigger beside them fires")
	check(core.quest_status("mod_a.dis_trigger") == "completed", "a disabled trigger keeps no quest alive")
	-- inside a branch
	check(V("dis_branch", "k") == 1, "a disabled branch takes its first way, its conditions unread")
	local qb = core.quest_state("mod_a.dis_branch")
	check(core.quest_status("mod_a.dis_branch") == "active", "a disabled flow.end with no way on ends its branch, not the quest")
	check(qb.tokens.w ~= nil, "the other branch goes on and waits")
	mock.add_item("bread", true)
	mock.ticks(2)
	check(core.quest_status("mod_a.dis_branch") == "completed", "and the quest ends where that branch ends")
	-- a save in the middle keeps nothing of a disabled node
	check(next(core.quest_state("mod_a.dis_wait").tokens) == nil, "no token of a disabled node is ever saved")
	-- the type of the key is checked
	local bad = codes_of([[return { nq = 1, id = "x", nodes = { { id = "s", kind = "trigger.start", disabled = "yes", out = { next = "e" } }, { id = "e", kind = "flow.end" } } }]])
	check(bad.E006 == 1, "disabled must be true or false (E006)")
end
end)()

-- ============================================================================ (z30) saves: a module away
-- What a module brings never enters the original game's save format, and nothing of it is lost
-- while the module is away (SAVE_SCRIPTS.md): the quest runtime keeps an absent module's records
-- untouched and runs none of them; xms.storage is the module's own table in its chunk of the save;
-- what the game's own scripts would write about a module's object into .scop / .scoc is kept in
-- that chunk instead and put back when the module is there again.
;(function()
local function deep_equal(a, b)
	if (a == b) then return true end
	if (type(a) ~= "table" or type(b) ~= "table") then return false end
	for k, v in pairs(a) do if not (deep_equal(v, b[k])) then return false end end
	for k in pairs(b) do if (a[k] == nil) then return false end end
	return true
end
local copy = function(t) return xms_nq_util.copy(t) end

local function instance_uid()
	local st = xms_nq.get_state()
	for uid in pairs((st and st.quests) or {}) do
		if (string.find(uid, "#", 1, true)) then return uid end
	end
	return nil
end

local function module_entry(id)
	for _, m in ipairs(mock.opts.modules) do if (m.id == id) then return m end end
end

-- a save and a load: a new Lua state reads what the last one wrote
local function reload()
	mock.reload()
	mock.first_update()
	return xms_nq
end

section("(z30) a quest saved mid-way is kept while its module is away")
setup()
mock.first_update()
local core = xms_nq
do
	local qs = core.quest_state(UID_A)
	check(qs and qs.status == "active" and qs.tokens.fetch ~= nil, "linear_fetch waits on its fetch node")
	check(qs and qs.mod == "mod_a", "the record names its module")
	check(core.set_global("mod_a", "kept_flag", 7) == true, "a global of the module is set")
	local before = copy(core.get_state().quests[UID_A])

	module_entry("mod_a").enabled = false
	core = reload()
	check(core.is_ready(), "the runtime starts without the module")
	check(core.quests()[UID_A] == nil, "no quest of it is loaded")
	check(core.is_kept(UID_A) and core.quest_state(UID_A) == nil, "its record is kept, out of everyone's reach")
	check(core.quest_status(UID_A) == "inactive", "a query sees no quest at all")
	check(deep_equal(core.get_state().quests[UID_A], before), "the saved state is untouched")
	mock.add_item("bread", true)
	mock.add_item("bread", true)
	mock.ticks(4)
	check(deep_equal(core.get_state().quests[UID_A], before), "not run, not ticked: what it waits for changes nothing")
	check(core.get_global("mod_a", "kept_flag") == nil, "the module's global reads as unset")
	check(core.set_global("mod_a", "kept_flag", 8) == false, "and cannot be written")
	check(core.get_state().globals.mod_a.kept_flag == 7, "it is kept as it was")
	check(db.actor:get_task(T_BREAD, true) == nil, "its PDA task does not stay in progress in a game without it")
	mock.clear_log()
	xms_nq_console.exec("list")
	check(mock.log_has("kept for mod_a: %d+ record"), "nq list says what is kept and for whom")
	check(not mock.log_has("linear_fetch %[active%]"), "and lists none of it as a quest")
	mock.clear_log()
	xms_nq_console.exec("state " .. UID_A)
	check(mock.log_has("kept for mod_a"), "nq state says the quest is kept")
	check(xms_nq_console ~= nil and core.quest_state(UID_B) == nil, "every quest of the module is kept alike")

	-- a second save and load without the module
	core = reload()
	check(core.is_kept(UID_A) and deep_equal(core.get_state().quests[UID_A], before), "a save made without the module keeps it too")

	module_entry("mod_a").enabled = true
	core = reload()
	local back = core.quest_state(UID_A)
	check(back and back.status == "active" and back.tokens.fetch ~= nil, "the module is back: the quest stands on the node it was at")
	check(core.get_global("mod_a", "kept_flag") == 7, "its global variable is back")
	check(db.actor:get_task(T_BREAD, true) ~= nil, "its PDA task is in progress again")
	mock.add_item("bread", true)
	mock.add_item("bread", true)
	mock.ticks(3)
	check(core.quest_status(UID_A) == "completed", "and it carries on from there to its end")
end
if (failed > 0) then fail_dump() end

section("(z30) a quest the module no longer has is dropped with one line; nq forget drops what is kept")
do
	mock.deleted["mod_a/parallel_triggers.nqasset"] = true
	mock.clear_log()
	core = reload()
	check(core.get_state().quests[UID_B] == nil and not core.is_kept(UID_B), "the record of a removed quest of a present module is dropped")
	check(mock.log_count("the module no longer has this quest") == 1, "with one line")
	check(core.quest_state(UID_C) ~= nil, "the other quests of the module go on")
	mock.deleted["mod_a/parallel_triggers.nqasset"] = nil

	module_entry("mod_a").enabled = false
	core = reload()
	check(core.is_kept(UID_A) and core.is_kept(UID_C), "kept while away")
	mock.clear_log()
	xms_nq_console.exec("forget mod_b")
	check(mock.log_has("mod_b is here"), "nq forget refuses a module that is here")
	xms_nq_console.exec("forget mod_a")
	check(core.get_state().quests[UID_A] == nil and core.get_state().quests[UID_C] == nil, "nq forget drops every kept record of the module")
	check(core.get_state().globals.mod_a == nil, "and its global variables")
	check(xms_saves.forget("mod_a") == 0, "xms_saves.forget, the engine's way in, reaches the same place")
	for i = #db.actor._inv, 1, -1 do
		local it = db.actor._inv[i]
		if (it:section() == "bread") then mock.remove_item(it) end
	end
	module_entry("mod_a").enabled = true
	core = reload()
	local fresh = core.quest_state(UID_A)
	check(fresh and fresh.status == "active" and fresh.tokens.fetch ~= nil, "brought back after a forget, a quest starts anew")
end
if (failed > 0) then fail_dump() end

section("(z30) a behaviour graph of a module that is away is kept; the game's NPC it drove goes free")
setup()
mock.add_path("qa_walk", { vector():set(0, 0, 0), vector():set(10, 0, 10) })
mock.add_path("qa_look", { vector():set(11, 0, 11) })
mock.add_path("qa_post", { vector():set(20, 0, 20) })
mock.first_update()
do
	xms_nq_console.exec("activate mod_b.beh_caller")
	mock.ticks(2)
	local inst = instance_uid()
	check(inst ~= nil and mock.applied[wolf:id()] and mock.applied[wolf:id()].scheme == "walker", "wolf walks the behaviour's step")
	local rec = copy(xms_nq.get_state().quests[inst])
	local caller_refs = copy(xms_nq.quest_state("mod_b.beh_caller").refs)
	check(next(caller_refs) ~= nil, "the caller holds refs")
	module_entry("mod_b").enabled = false
	core = reload()
	check(core.is_kept(inst) and core.quest_state(inst) == nil, "the instance is kept")
	check(core.is_kept("mod_b.beh_caller"), "and so is the quest that started it")
	check(deep_equal(core.get_state().quests[inst], rec), "its state is untouched")
	check(mock.applied[wolf:id()].scheme == "nil", "wolf, an NPC of the game, is let go of the step")
	mock.ticks(6)
	check(mock.applied[wolf:id()].scheme == "nil", "and nothing hands it back while the module is away")
	check(deep_equal(core.get_state().quests[inst], rec), "the instance stays as it was")
	module_entry("mod_b").enabled = true
	-- what the save held for wolf: its own logic (the step's file is never written into it)
	db.storage[wolf:id()].ini_filename = "<customdata>"
	core = reload()
	mock.ticks(2)
	check(not core.is_kept(inst) and core.quest_state(inst) ~= nil, "the module is back: the instance is restored")
	check(mock.applied[wolf:id()].scheme == "walker", "and wolf is given its step again")
	check(deep_equal(core.quest_state("mod_b.beh_caller").refs, caller_refs), "the caller's refs are intact")
end
if (failed > 0) then fail_dump() end

section("(z30) what a quest puts into the world is declared its module's; what it gives the player is not")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.overrides["mod_a/own.nqasset"] = [[return { nq = 1, id = "own", nodes = {
	{ id = "s", kind = "trigger.start", out = { next = "e" } },
	{ id = "e", kind = "flow.end", on_enter = {
		{ kind = "spawn.squad", params = { section = "simulation_boar", smart = "esc_smart_terrain_2_12", ref = "sq" } },
		{ kind = "spawn.object", params = { section = "medkit", place = { level = "l01_escape", pos = { 5, 0, 5 } }, ref = "box" } },
		{ kind = "item.give", params = { section = "medkit" } },
	} },
} }]]
mock.first_update()
do
	local qs = xms_nq.quest_state("mod_a.own")
	local sq, box = qs and qs.refs.sq, qs and qs.refs.box
	check(sq and mock.owned[sq.id] == "mod_a", "the squad a quest spawned is its module's")
	local members, owned = 0, 0
	local se = sq and mock.se[sq.id]
	pcall(function()
		for k in se:squad_members() do
			members = members + 1
			if (mock.owned[k.id] == "mod_a") then owned = owned + 1 end
		end
	end)
	check(members > 0 and owned == members, "and every member it was made with (" .. owned .. "/" .. members .. ")")
	check(box and mock.owned[box.id] == "mod_a", "a world object a quest spawned is its module's")
	local medkit
	for _, item in ipairs(db.actor._inv) do if (item:section() == "medkit") then medkit = item end end
	check(medkit and mock.owned[medkit:id()] == nil, "an item handed to the player stays his own")
end
if (failed > 0) then fail_dump() end
end)()

;(function()
-- ---------------------------------------------------------------------------- stock stand-ins
-- The stock writers and readers, reduced to what they write (the field order and the pairs
-- walk of the real ones), so the wrappers run over them exactly as over the game's.
local function new_packet()
	local p = { out = {}, i = 0 }
	local function w(kind) return function(self, v) self.out[#self.out + 1] = { kind, v } end end
	local function r() return function(self) self.i = self.i + 1 local e = self.out[self.i] return e and e[2] end end
	p.w_u8, p.w_u16, p.w_bool, p.w_stringZ = w("u8"), w("u16"), w("bool"), w("s")
	p.r_u8, p.r_u16, p.r_bool, p.r_stringZ = r(), r(), r(), r()
	return p
end
local function same_packet(a, b)
	if (#a.out ~= #b.out) then return false end
	for i = 1, #a.out do
		if (a.out[i][1] ~= b.out[i][1] or a.out[i][2] ~= b.out[i][2]) then return false end
	end
	return true
end
local function packet_has(p, v)
	for _, e in ipairs(p.out) do if (e[2] == v) then return true end end
	return false
end
local function obj(id, name, fields)
	local o = { id = id }
	o.name = function() return name end
	for k, v in pairs(fields or {}) do o[k] = v end
	return o
end
local function tbl_size(t) local n = 0 for _ in pairs(t) do n = n + 1 end return n end
local copy = function(t) return xms_nq_util.copy(t) end
local function num(s) return (s ~= "nil") and tonumber(s) or nil end

local stock -- what make_stock made for this Lua state
local saved = {} -- what a write produced, read back in a later Lua state
local orig_sim_board = rawget(_G, "sim_board")
local function make_stock()
	local s = { assigned = {}, m_data = { se_object = {}, game_object = {}, actor_contacts = {} } }
	local smart = {}
	function smart.STATE_Write(self, p)
		p:w_u8(tbl_size(self.arriving_npc))
		for k in pairs(self.arriving_npc) do p:w_u16(k) end
		p:w_u8(tbl_size(self.npc_info))
		for id, info in pairs(self.npc_info) do
			p:w_u16(id)
			p:w_stringZ(info.job and info.job.section or "nil")
			p:w_bool(info.begin_job)
			p:w_stringZ(tostring(info.need_job))
		end
		p:w_bool(false)
		p:w_stringZ(tostring(self.faction))
	end
	function smart.STATE_Read(self, p)
		self.need_init_npc = true
		self.arriving_npc = {}
		for _ = 1, p:r_u8() do local id = p:r_u16() if (id < 65535) then self.arriving_npc[id] = false end end
		self.load_info = {}
		for _ = 1, p:r_u8() do
			local id = p:r_u16()
			self.load_info[id] = { job_section = p:r_stringZ(), begin_job = p:r_bool(), need_job = p:r_stringZ() }
		end
		p:r_bool()
		self.faction = p:r_stringZ()
	end
	local squad = {}
	local SF = { "current_target_id", "assigned_target_id", "respawn_point_id", "respawn_point_prop_section", "smart_id" }
	function squad.STATE_Write(self, p)
		for _, f in ipairs(SF) do p:w_stringZ(tostring(self[f])) end
	end
	function squad.STATE_Read(self, p)
		self.current_target_id = num(p:r_stringZ())
		self.assigned_target_id = num(p:r_stringZ())
		self.respawn_point_id = num(p:r_stringZ())
		local sec = p:r_stringZ()
		self.respawn_point_prop_section = (sec ~= "nil") and sec or nil
		self.smart_id = num(p:r_stringZ())
		-- init_squad_on_load
		sim_board.get_sim_board():assign_squad_to_smart(self, self.smart_id)
	end
	local npc = {}
	function npc.STATE_Write(self, p)
		p:w_u16(self.m_smart_terrain_id)
		local off = db.offline_objects[self.id]
		p:w_stringZ(tostring(off and off.active_section))
	end
	function npc.STATE_Read(self, p)
		self.m_smart_terrain_id = p:r_u16()
		local sect = p:r_stringZ()
		db.offline_objects[self.id] = db.offline_objects[self.id] or {}
		db.offline_objects[self.id].active_section = (sect ~= "nil") and sect or nil
	end
	function squad.on_register(self) s.registered = (s.registered or 0) + 1 end
	function npc.on_register(self) s.registered = (s.registered or 0) + 1 end
	s.originals = { smart_w = smart.STATE_Write, squad_w = squad.STATE_Write, npc_w = npc.STATE_Write }
	rawset(_G, "smart_terrain", { se_smart_terrain = smart })
	rawset(_G, "sim_squad_scripted", { sim_squad_scripted = squad })
	rawset(_G, "se_stalker", { se_stalker = npc })
	rawset(_G, "se_monster", nil)
	rawset(_G, "sim_board", { get_sim_board = function()
		return { assign_squad_to_smart = function(_, sq, sid) s.assigned[#s.assigned + 1] = { sq.id, sid } end }
	end })
	local asm = {}
	asm.get_state = function() return s.m_data end
	asm.CALifeStorageManager_capture_save = function()
		SendScriptCallback("save_state", s.m_data)
		return "saved"
	end
	asm.CALifeStorageManager_load = function(fname, id, present, data)
		s.m_data = data or { se_object = {}, game_object = {}, actor_contacts = {} }
		SendScriptCallback("load_state", s.m_data)
	end
	rawset(_G, "alife_storage_manager", asm)
	s.asm = asm
	xr_logic.save_obj = function(o, p)
		local st = db.storage[o:id()]
		p:w_stringZ(st.ini_filename or "")
		p:w_stringZ(st.section_logic or "")
		p:w_stringZ(st.active_section or "")
		p:w_stringZ(st.gulag_name or "")
	end
	s.originals.save_obj = xr_logic.save_obj
	xr_logic.xms_saves_wrapped = nil
	db.offline_objects = db.offline_objects or {}
	return s
end

-- a new Lua state: the stock scripts, then this file as one of the [common] scripts, then
-- on_game_start; the save is read by the storage manager before any object
local function lua_state(m_data)
	mock.rebuild()
	stock = make_stock()
	local _ = xms_saves
	xms_saves.on_game_start()
	stock.asm.CALifeStorageManager_load("save", "0", true, m_data)
	return stock
end
local function save_game() stock.asm.CALifeStorageManager_capture_save("save") end

local MODS = {
	{ id = "mod_m", root = FIXTURES .. "\\no_assets" },
	{ id = "mod_r", root = FIXTURES .. "\\no_assets" },
}
local function module_entry(id) for _, m in ipairs(MODS) do if (m.id == id) then return m end end end
mock.setup({ scripts_dir = SCRIPTS, config_dir = CONFIG, appdata_dir = HERE, modules = MODS, verbose = verbose })
mock.fresh()

section("(z30) xms.storage: the module's own table, written back by itself at every save")
lua_state()
do
	check(xms.storage_api == 1 and type(xms.storage) == "function", "the api is there for every Lua state")
	local t = xms.storage("mod_m")
	check(type(t) == "table" and next(t) == nil, "a new game: an empty table")
	check(xms.storage("mod_m") == t, "the same table on every call")
	t.counter = 3
	t.name = "Волк"
	t.flags = { a = true, b = false, list = { 1, 2.5, "x" } }
	t.when = game.CTime()
	t.fn = function() end
	t[true] = "a boolean key"
	mock.clear_log()
	save_game()
	check(mock.log_count("xms.storage%(mod_m%): fn is a function and is not saved") == 1, "a value that cannot be saved is refused with one line naming it")
	save_game()
	check(mock.log_count("fn is a function") == 1, "and only once")
	local blob = mock.blobs["mod_m"]
	check(type(blob) == "string" and string.sub(blob, 1, 1) == string.char(0), "the chunk now holds more than the module's own string")
	xms.save_data("mod_r", "raw bytes " .. string.char(0, 1, 2))
	check(mock.blobs["mod_r"] == "raw bytes " .. string.char(0, 1, 2), "a module that only saves its own string gets exactly that string in its chunk")
	xms.save_data("mod_m", "my own")
	check(xms.load_data("mod_m") == "my own", "beside its storage, a module's own string reads back as it was written")
end
lua_state()
do
	local t = xms.storage("mod_m")
	check(t.counter == 3 and t.name == "Волк", "a load: the values are back")
	check(t.flags and t.flags.a == true and t.flags.b == false and t.flags.list[2] == 2.5 and t.flags.list[3] == "x", "nested tables too")
	check(t.when ~= nil and getmetatable(t.when) == getmetatable(game.CTime()), "a game time is a game time again")
	check(t.fn == nil and t[true] == "a boolean key", "what was refused is not there, the rest is")
	check(xms.load_data("mod_m") == "my own", "the module's own string survived the storage")
	xms.save_data("mod_m", "changed")
	save_game()
	check(xms.storage("mod_m").counter == 3, "and the module's own string does not erase the storage")
end
lua_state()
do
	check(xms.storage("mod_m").counter == 3 and xms.load_data("mod_m") == "changed", "both users of the chunk keep their part")
	-- a module away: nothing of the script side can write its chunk
	local kept = mock.blobs["mod_m"]
	module_entry("mod_m").enabled = false
	lua_state()
	check(xms.storage("mod_m") == nil, "a module that is away has no storage to hand out")
	check(xms.save_data("mod_m", "x") == false and xms.load_data("mod_m") == nil, "and its chunk can be neither written nor read")
	save_game()
	check(mock.blobs["mod_m"] == kept, "a save made without it leaves its chunk byte for byte")
	module_entry("mod_m").enabled = true
	lua_state()
	check(xms.storage("mod_m").counter == 3, "the module is back: so is its storage")
	-- read before the save is: the same table, refreshed with what the save holds
	mock.rebuild()
	stock = make_stock()
	local _ = xms_saves
	local early = xms.storage("mod_m")
	early.counter = 99
	xms_saves.on_game_start()
	stock.asm.CALifeStorageManager_load("save", "0", true, nil)
	check(xms.storage("mod_m") == early and early.counter == 3, "a table handed out before the save was read gets the save's contents")
	-- a damaged chunk: a length that is no length is a bad value, and the read ends
	check(xms_saves.decode_value("{s-4:") == nil and xms_saves.decode_value("{s1.5:ab}") == nil, "a string of a negative or broken length reads as nothing, at once")
	check(xms_saves.decode_value("{s1:as1:b}").a == "b", "and a sound one still reads")
end
if (failed > 0) then fail_dump() end

section("(z30) a smart terrain of the game: a module's NPCs are kept out of what it writes")
mock.owners = { [501] = "mod_m", [502] = "mod_m", [910] = "mod_m", [960] = "mod_m" }
lua_state()
do
	local function a_smart()
		return obj(900, "esc_smart_terrain_5_7", {
			arriving_npc = { [601] = true, [501] = true },
			npc_info = {
				[602] = { job = { section = "logic@walker_1" }, begin_job = true, need_job = "nil" },
				[502] = { job = { section = "logic@guard_2" }, begin_job = false, need_job = "logic@camp" },
			},
			faction = "stalker",
		})
	end
	-- byte for byte when nothing of a module is involved
	local plain = obj(901, "esc_smart_terrain_1_1", { arriving_npc = { [601] = true }, npc_info = { [602] = { begin_job = true, need_job = "nil" } }, faction = "stalker" })
	local p1, p2 = new_packet(), new_packet()
	stock.originals.smart_w(plain, p1)
	smart_terrain.se_smart_terrain.STATE_Write(plain, p2)
	check(smart_terrain.se_smart_terrain.STATE_Write ~= stock.originals.smart_w, "the smart terrain writer is wrapped")
	check(same_packet(p1, p2), "a smart terrain with nothing of a module writes exactly what it always did")
	local s = a_smart()
	local p = new_packet()
	smart_terrain.se_smart_terrain.STATE_Write(s, p)
	check(not packet_has(p, 501) and not packet_has(p, 502), "no id of a module's NPC reaches the stock record")
	check(packet_has(p, 601) and packet_has(p, 602) and packet_has(p, "logic@walker_1"), "the game's own NPCs are written with their jobs")
	check(s.arriving_npc[501] == true and s.npc_info[502] and s.npc_info[502].job.section == "logic@guard_2", "and the smart terrain still holds them all after the write")
	local r = xms_saves.record("mod_m", "smart", 900)
	check(r and r.name == "esc_smart_terrain_5_7" and r.a[1] == 501 and r.i[502] and r.i[502].j == "logic@guard_2" and r.i[502].n == "logic@camp", "what was taken out is kept for the module")
	saved.smart = p
end
lua_state()
do
	local s = obj(900, "esc_smart_terrain_5_7", {})
	saved.smart.i = 0
	smart_terrain.se_smart_terrain.STATE_Read(s, saved.smart)
	check(s.arriving_npc[601] == false and s.arriving_npc[501] == false, "a load with the module: the NPC it expected is expected again")
	check(s.load_info[602] and s.load_info[502] and s.load_info[502].job_section == "logic@guard_2" and s.load_info[502].begin_job == false
		and s.load_info[502].need_job == "logic@camp", "and the one it held is back on its job")
	-- a stranger under the same id is not given the record
	local other = obj(900, "some_other_smart", {})
	saved.smart.i = 0
	smart_terrain.se_smart_terrain.STATE_Read(other, saved.smart)
	check(other.arriving_npc[501] == nil and other.load_info[502] == nil, "an object of another name under the id gets nothing")

	module_entry("mod_m").enabled = false
	local kept = mock.blobs["mod_m"]
	lua_state()
	local away = obj(900, "esc_smart_terrain_5_7", {})
	saved.smart.i = 0
	smart_terrain.se_smart_terrain.STATE_Read(away, saved.smart)
	check(away.arriving_npc[501] == nil and away.load_info[502] == nil, "a load without the module: none of its NPCs is in the smart terrain")
	check(away.arriving_npc[601] == false and away.load_info[602] ~= nil, "the game's own are")
	-- the session without it plays on and saves
	away.npc_info = { [602] = { job = { section = "logic@walker_1" }, begin_job = true, need_job = "nil" } }
	local p = new_packet()
	smart_terrain.se_smart_terrain.STATE_Write(away, p)
	save_game()
	check(mock.blobs["mod_m"] == kept, "a save without the module: what is kept for it stays byte for byte")
	saved.smart_away = p

	module_entry("mod_m").enabled = true
	lua_state()
	local back = obj(900, "esc_smart_terrain_5_7", {})
	saved.smart_away.i = 0
	smart_terrain.se_smart_terrain.STATE_Read(back, saved.smart_away)
	check(back.arriving_npc[501] == false and back.load_info[502] and back.load_info[502].job_section == "logic@guard_2",
		"the module is back: its NPCs return to the smart terrain where they were")
end
if (failed > 0) then fail_dump() end

section("(z30) a squad of the game: a target, a smart or a respawn point of a module is written as none")
lua_state()
do
	local plain = obj(950, "stalker_sim_squad_1", { current_target_id = 900, assigned_target_id = 900, smart_id = 900 })
	local p1, p2 = new_packet(), new_packet()
	stock.originals.squad_w(plain, p1)
	sim_squad_scripted.sim_squad_scripted.STATE_Write(plain, p2)
	check(same_packet(p1, p2), "a squad with nothing of a module writes exactly what it always did")
	local sq = obj(951, "stalker_sim_squad_2", { current_target_id = 910, assigned_target_id = 910, smart_id = 910,
		respawn_point_id = 900, respawn_point_prop_section = "stalker_sim_squad_novice" })
	local p = new_packet()
	sim_squad_scripted.sim_squad_scripted.STATE_Write(sq, p)
	check(not packet_has(p, "910") and packet_has(p, "900"), "the module's smart is written as none, the game's respawn point as itself")
	check(sq.smart_id == 910 and sq.assigned_target_id == 910, "and the squad still has its target after the write")
	saved.squad = p
end
lua_state()
do
	local sq = obj(951, "stalker_sim_squad_2", {})
	saved.squad.i = 0
	sim_squad_scripted.sim_squad_scripted.STATE_Read(sq, saved.squad)
	check(sq.current_target_id == 910 and sq.assigned_target_id == 910 and sq.smart_id == 910, "a load with the module: target and smart are back")
	local last = stock.assigned[#stock.assigned]
	check(last and last[1] == 951 and last[2] == 910, "and the squad is assigned to its smart as the stock reader does")
	-- the squad found another target while the module was away: that one stays
	local moved = new_packet()
	for _, v in ipairs({ "900", "900", "nil", "nil", "900" }) do moved:w_stringZ(v) end
	local sq2 = obj(951, "stalker_sim_squad_2", {})
	sim_squad_scripted.sim_squad_scripted.STATE_Read(sq2, moved)
	check(sq2.smart_id == 900 and sq2.assigned_target_id == 900, "a squad that went elsewhere meanwhile is not sent back")
	-- by registration the module's smart is in the registry - or it was dropped with its section
	mock.se[910] = { id = 910, register_npc = function() end }
	sim_squad_scripted.sim_squad_scripted.on_register(sq)
	check(sq.smart_id == 910 and sq.assigned_target_id == 910 and stock.registered == 1, "a target that is there stays, and the stock registration runs")
	local sq3 = obj(951, "stalker_sim_squad_2", {})
	saved.squad.i = 0
	sim_squad_scripted.sim_squad_scripted.STATE_Read(sq3, saved.squad)
	mock.se[910] = nil
	mock.clear_log()
	sim_squad_scripted.sim_squad_scripted.on_register(sq3)
	check(sq3.smart_id == nil and sq3.assigned_target_id == nil and sq3.current_target_id == nil, "a target the module no longer has is set to none")
	check(mock.log_has("smart_id names nothing any more"), "with a line")
end
if (failed > 0) then fail_dump() end

section("(z30) an NPC of the game in a module's smart terrain, and a logic file the quest runtime made")
mock.blobs["xms.nq"] = xms_nq_util.encode({ v = 1, quests = {}, orders = { ["600"] = { tag = "xms_ord_600", by = "mod_m.guard_quest" } } })
lua_state()
do
	db.offline_objects[700] = { active_section = "walker@xms_ord_600" }
	local npc = obj(700, "esc_stalker_700", { m_smart_terrain_id = 910 })
	local p = new_packet()
	se_stalker.se_stalker.STATE_Write(npc, p)
	check(p.out[1][2] == 65535, "the module's smart terrain is not written into a stalker of the game")
	check(p.out[2][2] == "nil", "nor the section of a logic file the runtime made")
	check(npc.m_smart_terrain_id == 910 and db.offline_objects[700].active_section == "walker@xms_ord_600", "and the NPC keeps both")
	saved.npc = p
	-- xr_logic.save_obj, the packet path
	db.storage[600] = { ini_filename = "*xms_ord_600", section_logic = "logic@xms_ord_600", active_section = "walker@xms_ord_600", gulag_name = "" }
	local o600 = { id = function() return 600 end }
	local lp = new_packet()
	xr_logic.save_obj(o600, lp)
	check(lp.out[1][2] == "<customdata>" and lp.out[2][2] == "logic" and lp.out[3][2] == "", "a game NPC on a standing order is saved with its own logic")
	check(db.storage[600].ini_filename == "*xms_ord_600", "and keeps running the order")
	-- the .scoc path
	stock.m_data.game_object[600] = { name = "esc_stalker_600", xr_logic = { ini_filename = "*xms_ord_600", section_logic = "logic@xms_ord_600", active_section = "walker@xms_ord_600", gulag_name = "" } }
	stock.m_data.game_object[501] = { name = "mod_m_npc", xr_logic = { ini_filename = "*xms_ord_600", active_section = "walker@xms_ord_600" } }
	stock.m_data.game_object[602] = { name = "esc_stalker_602", xr_logic = { ini_filename = "*esc_smart_terrain_5_7", active_section = "logic@walker_1" } }
	save_game()
	local x = stock.m_data.game_object[600].xr_logic
	check(x.ini_filename == "<customdata>" and x.active_section == nil, "in .scoc too: the NPC's own logic, its section chosen anew on load")
	check(stock.m_data.game_object[501].xr_logic.ini_filename == "*xms_ord_600", "a module's NPC keeps it: its record is the module's")
	check(stock.m_data.game_object[602].xr_logic.ini_filename == "*esc_smart_terrain_5_7", "a smart terrain's job file is left alone")
end
lua_state()
do
	local npc = obj(700, "esc_stalker_700", {})
	saved.npc.i = 0
	se_stalker.se_stalker.STATE_Read(npc, saved.npc)
	check(npc.m_smart_terrain_id == 910, "a load with the module: the NPC belongs to its smart terrain again")
	mock.se[910] = { id = 910, register_npc = function() end }
	se_stalker.se_stalker.on_register(npc)
	check(npc.m_smart_terrain_id == 910, "it stays when the smart terrain is there at registration")
	local gone = obj(700, "esc_stalker_700", {})
	saved.npc.i = 0
	se_stalker.se_stalker.STATE_Read(gone, saved.npc)
	mock.se[910] = nil
	se_stalker.se_stalker.on_register(gone)
	check(gone.m_smart_terrain_id == 65535, "and is cleared when the module no longer has it: the engine would follow it to nothing")
	local other = new_packet()
	other:w_u16(900) other:w_stringZ("nil")
	local npc2 = obj(700, "esc_stalker_700", {})
	se_stalker.se_stalker.STATE_Read(npc2, other)
	check(npc2.m_smart_terrain_id == 900, "one that found another smart while the module was away keeps it")
end
if (failed > 0) then fail_dump() end

section("(z30) .scoc: tasks of task_manager.ltx a module made, and a module's companions")
mock.section_owners = { mod_m_task = "mod_m" }
lua_state()
do
	local live_npcs = { [501] = true, [601] = true }
	local fill = function(m)
		m.task_info = { stock_task = true, mod_m_task = true }
		m.task_objects = { stock_task = { status = "selected" }, mod_m_task = { status = "selected", stage = 2, inited_time = game.CTime() } }
		m.companion_squads = { [950] = false, [960] = false }
		m.non_task_companions = live_npcs
	end
	RegisterScriptCallback("save_state", fill)
	save_game()
	local m = stock.m_data
	check(m.task_info.stock_task == true and m.task_info.mod_m_task == nil and m.task_objects.mod_m_task == nil, "a module's task leaves the stock table")
	check(m.companion_squads[950] == false and m.companion_squads[960] == nil, "a module's companion squad leaves it too")
	check(m.non_task_companions[601] == true and m.non_task_companions[501] == nil, "and a module's companion")
	check(live_npcs[501] == true, "the companions script's own table is untouched")
	local tr = xms_saves.record("mod_m", "task", "manager")
	check(tr and tr.mod_m_task and tr.mod_m_task.stage == 2, "the task is kept for the module")
	saved.m_data = { task_info = m.task_info, task_objects = m.task_objects, companion_squads = m.companion_squads, non_task_companions = m.non_task_companions, se_object = {}, game_object = {}, actor_contacts = {} }
end
do
	local seen = nil
	mock.rebuild()
	stock = make_stock()
	local _ = xms_saves
	xms_saves.on_game_start()
	RegisterScriptCallback("load_state", function(m) seen = { task = m.task_info and m.task_info.mod_m_task, stage = m.task_objects and m.task_objects.mod_m_task and m.task_objects.mod_m_task.stage,
		squad = m.companion_squads and m.companion_squads[960], npc = m.non_task_companions and m.non_task_companions[501] } end)
	stock.asm.CALifeStorageManager_load("save", "0", true, copy(saved.m_data))
	check(seen and seen.task == true and seen.stage == 2, "a load with the module: the task is in the table before any reader sees it")
	check(seen and seen.squad == false and seen.npc == true, "and so are its companions")
	module_entry("mod_m").enabled = false
	seen = nil
	mock.rebuild()
	stock = make_stock()
	local _ = xms_saves
	xms_saves.on_game_start()
	RegisterScriptCallback("load_state", function(m) seen = { task = m.task_info and m.task_info.mod_m_task, squad = m.companion_squads and m.companion_squads[960] } end)
	stock.asm.CALifeStorageManager_load("save", "0", true, copy(saved.m_data))
	check(seen and seen.task == nil and seen.squad == nil, "a load without the module: neither is there")
	module_entry("mod_m").enabled = true
end
if (failed > 0) then fail_dump() end

section("(z30) without the engine's ownership calls nothing is wrapped")
mock.no_saves_api = true
lua_state()
do
	check(smart_terrain.se_smart_terrain.STATE_Write == stock.originals.smart_w and sim_squad_scripted.sim_squad_scripted.STATE_Write == stock.originals.squad_w
		and se_stalker.se_stalker.STATE_Write == stock.originals.npc_w and xr_logic.save_obj == stock.originals.save_obj, "the stock functions are the stock functions")
	check(type(xms.storage) == "function", "xms.storage is there all the same")
end
mock.no_saves_api = nil
mock.owners = {}
mock.section_owners = {}
xr_logic.save_obj = nil
rawset(_G, "smart_terrain", nil) rawset(_G, "sim_squad_scripted", nil) rawset(_G, "se_stalker", nil)
rawset(_G, "sim_board", orig_sim_board) rawset(_G, "alife_storage_manager", nil)
mock.rebuild()
if (failed > 0) then fail_dump() end
end)()

section("(z31) radio.play / radio.reset: a radio is told its playlist through the radio script")
do
	setup()
	local calls = {}
	local stub = { set = function(target, value, next_track)
		calls[#calls + 1] = { target = target, value = value, next_track = next_track }
		if (value == "mod_a.broken") then return false, "not a playlist: mod_a.broken" end
		return true
	end }
	rawset(_G, "xms_radio", stub)
	mock.overrides["mod_a/radio.nqasset"] = [[return { nq = 1, id = "radio", nodes = {
		{ id = "start", kind = "trigger.start", out = { next = "s" } },
		{ id = "s", kind = "flow.step", on_enter = {
			{ kind = "radio.play", params = { radio = { story = "esc_bar_radio" }, playlist = "night" } },
			{ kind = "radio.play", params = { radio = { story = "esc_bar_radio" }, playlist = "other_mod.day", next_track = true } },
			{ kind = "radio.play", params = { radio = { story = "esc_bar_radio" }, playlist = "off" } },
			{ kind = "radio.play", params = { radio = { story = "esc_bar_radio" }, playlist = "game" } },
			{ kind = "radio.play", params = { radio = { story = "esc_bar_radio" }, playlist = "broken" } },
			{ kind = "radio.reset", params = { radio = { story = "esc_bar_radio" } } },
			{ kind = "info.give", params = { info = "radio_done" } },
		}, out = { next = "e" } },
		{ id = "e", kind = "flow.end" },
	} }]]
	mock.first_update()
	check(#calls == 6, "every radio action reached the radio script (" .. tostring(#calls) .. ")")
	check(calls[1] and calls[1].target == "esc_bar_radio" and calls[1].value == "mod_a.night" and calls[1].next_track == false,
		"a playlist named by its id is the graph's own module's, the name of a level's radio goes as written, the track is cut")
	check(calls[2] and calls[2].value == "other_mod.day" and calls[2].next_track == true, "another module's playlist, at the next track")
	check(calls[3] and calls[3].value == "off" and calls[4] and calls[4].value == "game", "off and game go as they are")
	check(calls[6] and calls[6].value == nil, "radio.reset takes the binding away")
	check(has_alife_info("radio_done"), "a playlist the radio script refuses stops nothing")
	local q = xms_nq_load.load_asset("mod_x", "inline.nqasset", [[return { nq = 1, id = "x", nodes = {
		{ id = "s", kind = "trigger.start", on_enter = { { kind = "radio.play", params = { radio = { story = "r" }, playlist = "a b" } } }, out = { next = "e" } },
		{ id = "e", kind = "flow.end" },
	} }]])
	check(not q.valid, "a playlist that is no name is refused when the graph loads")
	rawset(_G, "xms_radio", nil)
	calls = {}
	mock.overrides["mod_a/radio.nqasset"] = nil
end
if (failed > 0) then fail_dump() end

-- What a quest lays out for the player is no NPC's to take while the quest runs
-- (keep_from_npcs); a restrictor spawned with a radius is a zone; an object of the level or
-- of the module's scene is named by its name. Its own function: the main chunk is at Lua's
-- 200-local ceiling.
do
local function z32_run()
section("(z32) keep_from_npcs, a spawned restrictor's sphere, an object by its name")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
mock.move_actor(0, 0, 0)
mock.add_container("inventory_box", "z32_box", false)
-- the engine's restrictor methods, on the mock's server entities
local se_mt = getmetatable(mock.new_se("probe"))
se_mt.clear_shapes = function(self) self._shapes = {} end
se_mt.add_sphere = function(self, offset, r) self._shapes = self._shapes or {} table.insert(self._shapes, r) end
local placed = mock.new_se("space_restrictor")
placed._name = "mod_a.z32_zone"
-- an object of the level of the same plain name: the module's own is found first
local level_own = mock.new_se("space_restrictor")
level_own._name = "z32_zone"
mock.overrides["mod_a/kp.nqasset"] = [[return { nq = 1, id = "kp", nodes = {
	{ id = "start", kind = "trigger.start", out = { next = "make" } },
	{ id = "make", kind = "flow.step", on_enter = {
		{ kind = "item.spawn", params = { where = { into = { story = "z32_box" } }, section = "wpn_ak74", ref = "kept" } },
		{ kind = "item.spawn", params = { where = { into = { story = "z32_box" } }, section = "medkit", keep_from_npcs = false, ref = "free" } },
		{ kind = "spawn.object", params = { section = "space_restrictor", place = { level = "l01_escape", pos = { 5, 0, 5 } }, radius = 4, ref = "zone" } },
		{ kind = "object.remove", params = { target = { name = "z32_zone" } } },
	}, out = { next = "wait" } },
	{ id = "wait", kind = "wait.when", cond = { { kind = "has_info", params = { info = "z32_end" } } }, out = { done = "fin" } },
	{ id = "fin", kind = "flow.end" },
} }]]
mock.first_update()
local core = xms_nq
local qs = core.quest_state("mod_a.kp")
check(qs ~= nil and qs.status == "active", "the quest waits")
local kept_id = qs and qs.refs.kept and qs.refs.kept.id
local free_id = qs and qs.refs.free and qs.refs.free.id
check(kept_id ~= nil and core.kept_from_npcs(kept_id), "an item spawned with the default is kept from NPCs")
check(free_id ~= nil and not core.kept_from_npcs(free_id), "keep_from_npcs = false leaves it to anyone")
local zone = qs and qs.refs.zone and mock.se[qs.refs.zone.id]
check(zone ~= nil and zone._shapes ~= nil and zone._shapes[1] == 4, "a restrictor spawned with a radius is that sphere")
check(mock.se[placed.id] == nil, "object.remove takes away an object named by its name in the module's scene")
check(mock.se[level_own.id] ~= nil, "the level's object of the same plain name is left alone")
-- the kept instances outlive a save and a load
mock.ticks(1)
mock.reload()
mock.first_update()
core = xms_nq
check(core.kept_from_npcs(kept_id), "kept after a save and a load")
-- an id the simulator hands to something else is no quest item
local se = mock.se[kept_id]
se._section = "bread"
check(not core.kept_from_npcs(kept_id), "an id now worn by another section is not kept")
se._section = "wpn_ak74"
-- the quest ends: what it kept is anyone's
db.actor:give_info_portion("z32_end")
mock.ticks(3)
check(core.quest_state("mod_a.kp").status == "completed", "the quest ran to its end")
check(not core.kept_from_npcs(kept_id), "a quest that ended keeps nothing")
se_mt.clear_shapes, se_mt.add_sphere = nil, nil
mock.overrides["mod_a/kp.nqasset"] = nil
end
z32_run()
end
if (failed > 0) then fail_dump() end

-- A signal's plain name is its own module's from version 2 of the format: two modules that
-- both send "done" no longer start each other's quests. "<module>.<name>" listens to one other
-- module, "*.<name>" to every module; a version 1 graph keeps hearing every module (its plain
-- names are lifted to "*.<name>"). Its own function: the main chunk is at the 200-local ceiling.
do
local function z33_run()
section("(z33) signals: a plain name is the own module's from nq 2; nq 1 graphs keep hearing all")
setup()
for _, f in ipairs({ "linear_fetch", "dialog_branching", "parallel_triggers" }) do
	mock.deleted["mod_a/" .. f .. ".nqasset"] = true
end
local function listener(id, nq, name)
	return "return { nq = " .. nq .. ", id = \"" .. id .. "\", vars = { n = 0 }, nodes = {\n" ..
		"{ id = \"t\", kind = \"trigger.when\", params = { [\"repeat\"] = true }, cond = { { kind = \"event.signal\", params = { name = \"" .. name .. "\" } } }, out = { next = \"s\" } },\n" ..
		"{ id = \"s\", kind = \"flow.step\", on_enter = { { kind = \"var.add\", params = { name = \"n\", delta = 1 } } } },\n} }"
end
mock.overrides["mod_a/own2.nqasset"] = listener("own2", 2, "done")
mock.overrides["mod_a/any2.nqasset"] = listener("any2", 2, "*.done")
mock.overrides["mod_a/b2.nqasset"] = listener("b2", 2, "mod_b.done")
mock.overrides["mod_a/old1.nqasset"] = listener("old1", 1, "done")
mock.first_update()
local core = xms_nq
local function hits(id) local q = core.quest_state("mod_a." .. id) return q and q.vars.n or 0 end
core.emit({ name = "signal", signal = "done", module = "mod_b" })
mock.ticks(2)
check(hits("own2") == 0, "nq 2: another module's 'done' is not the own module's")
check(hits("any2") == 1 and hits("b2") == 1 and hits("old1") == 1, "nq 2: *.done and mod_b.done hear it, so does the nq 1 graph")
core.emit({ name = "signal", signal = "done", module = "mod_a" })
mock.ticks(2)
check(hits("own2") == 1, "nq 2: the own module's 'done' is heard")
check(hits("b2") == 1, "nq 2: mod_b.done does not hear mod_a")
check(hits("any2") == 2 and hits("old1") == 2, "every module's signal is heard by *.done and by the nq 1 graph")
-- a dotted name sent as it is (a script's, or a graph of before version 2) is heard by that name
mock.overrides["mod_a/dot1.nqasset"] = listener("dot1", 1, "phase.two")
mock.reload()
mock.first_update()
core = xms_nq
core.emit({ name = "signal", signal = "phase.two", module = "mod_c" })
mock.ticks(2)
core.emit({ name = "signal", signal = "phase.two" })
mock.ticks(2)
check(hits("dot1") == 2, "a dotted listener of version 1 hears the signal of that very name")
-- and a listener of version 1 that names a module and a dotted signal (`mod_c.x.go`) hears it
mock.overrides["mod_a/dot2.nqasset"] = listener("dot2", 1, "mod_c.x.go")
mock.reload()
mock.first_update()
core = xms_nq
core.emit({ name = "signal", signal = "x.go", module = "mod_c" })
mock.ticks(2)
check(hits("dot2") == 1, "a listener of version 1 hears <module>.<dotted signal>")
for _, f in ipairs({ "own2", "any2", "b2", "old1", "dot1", "dot2" }) do mock.overrides["mod_a/" .. f .. ".nqasset"] = nil end
end
z33_run()
end
if (failed > 0) then fail_dump() end

-- A module's waypoint path is "<module>.<name>" in the level, and its plain name too while
-- nobody else holds it: a graph of the module reaches its own path first, so two modules that
-- both draw patrol_1 walk their own; a name nobody of the module drew is the level's.
section("(z34) a module's own path is reached first by its plain name")
setup()
mock.first_update()
do
	local BK = xms_nq_behaviour.kinds()
	mock.add_path("patrol_1")
	mock.add_path("mod_b.patrol_1")
	mock.add_path("mod_x.patrol_1")
	local ictx = { uid = "mod_b.pat#1", node_id = "p", def = { module = "mod_b" },
		qs = { roles = { a = { ids = { wolf:id() } } }, steps = {}, refs = {} } }
	BK["npc.patrol"].run(ictx, { who = "a", route = "patrol_1" })
	local rec = mock.applied[wolf:id()]
	check(rec and string.find(rec.text, "path_walk = mod_b.patrol_1", 1, true) ~= nil, "the graph's module walks its own patrol_1")
	ictx.def.module = "mod_c"
	BK["npc.patrol"].run(ictx, { who = "a", route = "patrol_1" })
	rec = mock.applied[wolf:id()]
	check(rec and string.find(rec.text, "path_walk = patrol_1\n", 1, true) ~= nil, "a module that drew none walks the path of that name the level has")
	BK["npc.patrol"].run(ictx, { who = "a", route = "mod_x.patrol_1" })
	rec = mock.applied[wolf:id()]
	check(rec and string.find(rec.text, "path_walk = mod_x.patrol_1", 1, true) ~= nil, "another module's path named in full")
	mock.paths["patrol_1"], mock.paths["mod_b.patrol_1"], mock.paths["mod_x.patrol_1"] = nil, nil, nil
end
if (failed > 0) then fail_dump() end

-- What a graph of an older version is once it is read: the cases another reader of quests is held to as well.
section("(z35) every version is lifted to the newest")
-- Its own function: the main chunk is at the 200-local ceiling.
;(function()
	local function same(a, b)
		if (type(a) ~= "table" or type(b) ~= "table") then return a == b end
		for k, v in pairs(a) do if not (same(v, b[k])) then return false end end
		for k in pairs(b) do if (a[k] == nil) then return false end end
		return true
	end
	local cases = dofile(REPO .. "\\src\\tests\\data\\rules\\quest_versions.lua")
	check(#cases > 0, "there are cases")
	for _, case in ipairs(cases) do check(same(xms_nq_load.migrate(case.from), case.to), case.says) end
end)()

-- ============================================================================ summary
io.write(string.format("\n%d passed, %d failed\n", passed, failed))
if (failed > 0) then
	fail_dump()
	error("tests failed", 0)
end

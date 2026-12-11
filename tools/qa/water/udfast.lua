-- Members of luabind instances (LuaJIT's luaJIT_udata_fastindex): every case runs with the JIT on (twice, the second
-- run compiled) and with the JIT off, and both must equal a reference computed on plain Lua tables that behave the way
-- the instances do. One line per case:
-- "[qa] udfast <case> same|DIFFERENT jit=<n> interp=<n> ref=<n> jit_ms=<t> interp_ms=<t>".
-- The times compare one build with another: the same case on a build without the fast lookup is the baseline.

class "qa_udf_base"
function qa_udf_base:__init(n)
	self.n = n
	self.acc = 0
end
function qa_udf_base:step(i)
	self.acc = self.acc + i * self.n
	return self.acc
end
function qa_udf_base:scale()
	return self.n
end

class "qa_udf_child" (qa_udf_base)
function qa_udf_child:__init(n)
	super(n)
	self.ring = {}
end
function qa_udf_child:step(i)
	local r = qa_udf_base.step(self, i)
	self.ring[i % 8 + 1] = r
	return r + self:scale()
end

-- The same classes as plain tables.
local ref_base = {}
ref_base.__index = ref_base
function ref_base:step(i)
	self.acc = self.acc + i * self.n
	return self.acc
end
function ref_base:scale()
	return self.n
end
local ref_child = setmetatable({}, { __index = ref_base })
ref_child.__index = ref_child
function ref_child:step(i)
	local r = ref_base.step(self, i)
	self.ring[i % 8 + 1] = r
	return r + self:scale()
end
local function ref_new(n)
	return setmetatable({ n = n, acc = 0, ring = {} }, ref_child)
end

-- Fields, methods through the class table, a base method called by name, a member that is not there, a member that
-- appears late and goes again, and a method an instance overrides half way.
local function members(new)
	local o = new(3)
	local s = 0
	for i = 1, 30000 do
		s = s + o:step(i)
		if i % 1000 == 0 then o.n = o.n + 1 end
		if i == 15000 then o.late = 7 end
		s = s + (o.late or 0) + (o.missing == nil and 1 or 0)
		if i == 20000 then o.late = nil end
		if i == 25000 then o.scale = function(self) return self.n * 2 end end
	end
	return s + o.acc + o.ring[3]
end

-- Properties of a C++ class (vector's x, y, z): only the metamethod serves them.
local function props_ud()
	local v = vector():set(1, 2, 3)
	local s = 0
	for i = 1, 20000 do
		v.x = v.x + 1
		v.z = i
		s = s + v.y + v.x + v.z
	end
	return s
end
local function props_ref()
	local v = { x = 1, y = 2, z = 3 }
	local s = 0
	for i = 1, 20000 do
		v.x = v.x + 1
		v.z = i
		s = s + v.y + v.x + v.z
	end
	return s
end

-- A member a script stores on an engine object (its first store gives the object a table of its own), the object's
-- methods, and a member that is not there.
local function object_ud()
	local a = db.actor
	local s = 0
	for i = 1, 20000 do
		a.qa_udf = i
		s = s + a.qa_udf + a:id() * 0 + (a.qa_udf_missing == nil and 1 or 0)
		local p = a:position()
		s = s + (p.x - p.x)
	end
	a.qa_udf = nil
	return s + (a.qa_udf == nil and 1 or 0)
end
local function object_ref()
	local a = {}
	local s = 0
	for i = 1, 20000 do
		a.qa_udf = i
		s = s + a.qa_udf + 1
	end
	a.qa_udf = nil
	return s + 1
end

local function check(name, fn, ref)
	jit.on()
	jit.flush()
	local t0 = os.clock()
	local a = fn()
	local t1 = os.clock()
	local a2 = fn()
	local t2 = os.clock()
	jit.off()
	jit.flush()
	local t3 = os.clock()
	local b = fn()
	local t4 = os.clock()
	jit.on()
	local ok = a == ref and a2 == ref and b == ref
	printf(string.format("[qa] udfast %s %s jit=%.0f interp=%.0f ref=%.0f jit_ms=%.2f interp_ms=%.2f", name,
		ok and "same" or "DIFFERENT", a2, b, ref, (t2 - t1) * 1000, (t4 - t3) * 1000))
end

-- Calls made by 1000 runs of fn, as a call hook sees them.
local function calls(fn)
	if not (debug and debug.sethook) then return -1 end
	local n = 0
	debug.sethook(function() n = n + 1 end, "c")
	for _ = 1, 1000 do fn() end
	debug.sethook()
	return n - 1  -- the call of sethook that ends the count
end

local function reads(name, o, key)
	local function loop()
		local s = 0
		for _ = 1, 1000000 do if o[key] then s = s + 1 end end
		return s
	end
	jit.off(loop)
	local t0 = os.clock()
	loop()
	local interp = os.clock() - t0
	jit.on(loop)
	loop()
	t0 = os.clock()
	loop()
	local compiled = os.clock() - t0
	printf(string.format("[qa] udfast read %s interp_ns=%.1f jit_ns=%.1f", name, interp * 1000, compiled * 1000))
end

-- A member of a class type (matrix.c) keeps its owner alive: its getter, called in place of __index with the
-- instance and the key, must still bind the result to the instance. Counts the owners alive of 64.
local function depend()
	local weak = setmetatable({}, { __mode = "v" })
	local kept, alive = {}, 0
	for i = 1, 64 do
		local m = matrix():identity()
		weak[i] = m
		kept[i] = m.c
	end
	collectgarbage()
	collectgarbage()
	for i = 1, 64 do
		if weak[i] and kept[i] then alive = alive + 1 end
	end
	return alive
end

-- ini_file reads the parse it shares with every other ini_file of the file until it writes: two read the same, and
-- a write is the writer's alone, also for one opened after it.
local function inishare()
	local a, b = ini_file("system.ltx"), ini_file("system.ltx")
	local first
	a:section_for_each(function(name) first = first or name end)
	local ok = first ~= nil and a:section_count() == b:section_count() and a:line_count(first) == b:line_count(first)
	a:save_at_end(false)
	a:set_readonly(false)
	a:w_string(first, "qa_udfast_key", "1")
	local c = ini_file("system.ltx")
	return ok and a:line_exist(first, "qa_udfast_key") and not b:line_exist(first, "qa_udfast_key")
		and not c:line_exist(first, "qa_udfast_key") and b:section_count() == c:section_count()
end

local frames = 0
local function on_update()
	if not db.actor then return end
	frames = frames + 1
	if frames ~= 150 then return end
	check("members", function() return members(qa_udf_child) end, members(ref_new))
	check("props", props_ud, props_ref())
	check("object", object_ud, object_ref())
	jit.off()
	local o = qa_udf_child(3)
	local v = vector():set(1, 2, 3)
	printf(string.format("[qa] udfast calls member=%d method=%d prop=%d", calls(function() return o.n end),
		calls(function() return o.step end), calls(function() return v.x end)))
	local interp = depend()
	jit.on()
	printf(string.format("[qa] udfast depend interp=%d jit=%d of 64", interp, depend()))
	printf("[qa] udfast inishare " .. (inishare() and "ok" or "BROKEN"))
	reads("member", o, "n")
	reads("method", o, "scale")
	reads("prop", v, "x")
	local t = { n = 3 }
	reads("table", t, "n")
	printf("DA_WATER_PROBE_DONE")
	get_console():execute("flush")
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end

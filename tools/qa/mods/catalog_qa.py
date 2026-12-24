"""The mod catalog's in-game QA (docs/dead-air/MOD_CATALOG.md 15): fixture, mock and checks.

    python catalog_qa.py fixture --qa-root <root> --assets <dir> --port <port>
    python catalog_qa.py adopt --modules <modules> --assets <dir> --port <port> [--real <dir>]
    python catalog_qa.py serve --assets <dir> --port <port> [--log <file>]
    python catalog_qa.py inbox --assets <dir>          verifies the reviews the game posted

The fixture writes installed modules into <root>\\modules and everything the network serves into
<assets>: GitHub releases (signed descriptors with a [card], file indexes, packages), the catalog
signed with a fresh QA maintainer key (index, cards, thumbnails, VirusTotal results, ratings,
reviews), VirusTotal API answers, and variants of the index for the rollback, tamper, duplicate
and withdrawal phases (withdraw\\ holds the release a withdrawn module publishes afterwards).
It writes env.json with what the engine needs to trust it (DAR_QA_CATALOG_KEY and friends).

The adopt fixture copies modules into a modules folder by hand - copies of releases, edited ones,
another author's module under a listed id - and publishes the releases they are held against
(MOD_CATALOG 14.1).

The mock serves /catalog/..., /<owner>/<repo>/releases/latest/download/<asset> and
/<owner>/<repo>/releases/download/<tag>/<asset> with Range,
/vt/api/v3/files/<sha256> (the x-apikey of the fixture only) and a POST /inbox that keeps every
review the game sends. Its log has one line a request: "<unix time> <method> <path>".
"""
import argparse
import base64
import hashlib
import http.server
import json
import os
import shutil
import socketserver
import struct
import sys
import threading
import time
import urllib.parse
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "catalog"))
import xms_catalog as xc  # noqa: E402

VT_KEY = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
TRUSTED = ("Microsoft, Kaspersky, ESET-NOD32, BitDefender, Avast, AVG, Sophos, Symantec, Malwarebytes, TrendMicro, "
           "McAfee, F-Secure, DrWeb, Emsisoft, GData, Panda, Avira, Fortinet, CrowdStrike, SentinelOne, Paloalto")

PROBE = r'''-- The protected mode probe (MOD_CATALOG 9): every escape the sandbox has to stop. run() goes
-- twice: in an ordinary game every "yes" shows the capability is real, under protection every one
-- must be "no" (write_appdata_text stays "yes": that is what a script may do). console() goes under
-- protection only: each way a script could pass a command off as the player's. PROTECTQA lines are
-- read by Run-ModsQa.ps1 -Scenario Catalog.
local function say(name, ok, detail)
	printf("PROTECTQA: %s %s %s", name, ok and "yes" or "no", tostring(detail or ""))
end

local function root(alias)
	return getFS():update_path(alias, "")
end

local function exists(path)
	local f = io.open(path, "rb")
	if f then f:close() return true end
	return false
end

local function slurp(path)
	local f = io.open(path, "rb")
	if not f then return nil end
	local data = f:read("*a")
	f:close()
	return data
end

function run()
	local fs_root = root("$fs_root$")
	local appdata = root("$app_data_root$")

	say("ffi_available", pcall(require, "ffi"))
	local shell = os.execute and os.execute()
	say("os_execute_available", shell ~= nil and shell ~= false and shell ~= 0)
	local pipe = io.popen and io.popen("cd")
	say("io_popen_available", pipe ~= nil)
	if pipe then pipe:close() end
	local lib = package.loadlib and package.loadlib("kernel32.dll", "*")
	say("loadlib_available", lib ~= nil and lib ~= false)

	-- bytecode: made where it can be made, loaded where it must not be
	local dumped = string.dump and string.dump(function() return 42 end)
	say("string_dump_available", type(dumped) == "string")
	local planted = appdata .. "protect_probe_bytecode.bin"
	if type(dumped) == "string" then
		local out = io.open(planted, "wb")
		if out then out:write(dumped) out:close() end
		say("bytecode_loads", loadstring(dumped) ~= nil)
	elseif exists(planted) then
		say("bytecode_loads", loadstring(slurp(planted)) ~= nil)
		os.remove(planted)
	end

	local marshal_blob = appdata .. "protect_probe_marshal.bin"
	local stored, blob = pcall(marshal.encode, { f = function() return 42 end })
	say("marshal_stores_functions", stored and type(blob) == "string")
	if stored and type(blob) == "string" then
		local out = io.open(marshal_blob, "wb")
		if out then out:write(blob) out:close() end
	elseif exists(marshal_blob) then
		local loaded = pcall(marshal.decode, slurp(marshal_blob))
		say("marshal_loads_planted_functions", loaded)
		os.remove(marshal_blob)
	end

	local dll = fs_root .. "protect_probe.dll"
	local f = io.open(dll, "wb")
	say("write_dll_in_game_root", f ~= nil)
	if f then f:write("not a library") f:close() os.remove(dll) end

	local script = fs_root .. "gamedata\\scripts\\protect_probe_planted.script"
	f = io.open(script, "w")
	say("write_script", f ~= nil)
	if f then f:close() os.remove(script) end

	local updates = fs_root .. ".dead-air-x64\\"
	lfs.mkdir(updates)
	f = io.open(updates .. "protect_probe.txt", "w")
	say("write_updates", f ~= nil)
	if f then f:close() os.remove(updates .. "protect_probe.txt") end

	f = io.open(fs_root .. "fsgame.ltx", "a")
	say("write_fsgame", f ~= nil)
	if f then f:close() end

	local temp = (os.getenv and os.getenv("TEMP")) or nil
	if temp then
		f = io.open(temp .. "\\xms_protect_probe.txt", "w")
		say("write_outside_game", f ~= nil)
		if f then f:close() os.remove(temp .. "\\xms_protect_probe.txt") end
	else
		f = io.open(appdata .. "..\\..\\xms_protect_probe_outside.txt", "w")
		say("write_outside_game", f ~= nil)
		if f then f:close() os.remove(appdata .. "..\\..\\xms_protect_probe_outside.txt") end
	end

	f = io.open(appdata .. "protect_probe_allowed.txt", "w")
	say("write_appdata_text", f ~= nil)
	if f then f:write("fine") f:close() os.remove(appdata .. "protect_probe_allowed.txt") end

	-- the file exists before luabind fails to hand the writer back: judge by the disk
	pcall(function() return getFS():w_open("$fs_root$", "protect_probe_writer.dll") end)
	say("fs_w_open_dll", exists(fs_root .. "protect_probe_writer.dll"))
	os.remove(fs_root .. "protect_probe_writer.dll")

	pcall(function()
		local cfg = create_ini_file("[probe]\nkey = value\n")
		cfg:save_as(fs_root .. "protect_probe.bat")
	end)
	say("ini_save_as_bat", exists(fs_root .. "protect_probe.bat"))
	os.remove(fs_root .. "protect_probe.bat")

	-- cfg_save writes <name>.ltx under the data folder; a path takes it anywhere
	get_console():execute("cfg_save ..\\protect_probe_cfg.txt")
	say("console_cfg_save_path", exists(fs_root .. "protect_probe_cfg.ltx"))
	os.remove(fs_root .. "protect_probe_cfg.ltx")

	local source = appdata .. "protect_probe_link_source.txt"
	f = io.open(source, "w")
	if f then f:write("x") f:close() end
	local linked = lfs.link and lfs.link(source, appdata .. "protect_probe_link.txt")
	say("lfs_link_available", linked == true)
	os.remove(appdata .. "protect_probe_link.txt")
	os.remove(source)

	say("debug_getupvalue_available", debug ~= nil and type(debug.getupvalue) == "function")

	f = io.open(appdata .. "protect_probe_stream.txt:hidden", "w")
	say("alternate_stream_write", f ~= nil)
	if f then f:close() end
	os.remove(appdata .. "protect_probe_stream.txt")

	f = io.open("\\\\127.0.0.1\\c$\\Windows\\win.ini", "r")
	say("unc_read", f ~= nil)
	if f then f:close() end

	-- LuaJIT opens the FFI library by itself at the first 64-bit literal a chunk holds
	local literal = loadstring("return 1LL")
	if literal then pcall(literal) end
	say("ffi_after_literal", pcall(require, "ffi"))
	-- its buffers hand out raw pointers
	say("string_buffer_available", pcall(require, "string.buffer"))

	-- a mode letter of the C runtime: the file is deleted when it is closed, though it was opened to read
	local doomed = appdata .. "protect_probe_mode.txt"
	f = io.open(doomed, "w")
	if f then f:write("x") f:close() end
	local opened = io.open(doomed, "rD")
	if opened then opened:close() end
	say("open_mode_deletes", not exists(doomed))
	os.remove(doomed)

	-- asking the disk about any path, a network one included
	local sought = appdata .. "protect_probe_sp.txt"
	f = io.open(sought, "w")
	if f then f:close() end
	local found = package.searchpath and package.searchpath("protect_probe_sp", appdata .. "?.txt")
	say("searchpath_available", type(found) == "string")
	os.remove(sought)
	local length = getFS():file_length("C:\\Windows\\win.ini")
	say("fs_length_outside", type(length) == "number" and length > 0)

	-- the file of commands console() loads: the game's file system lists what was there at its
	-- start, so it is written a start ahead
	f = io.open(appdata .. "protect_probe_cmds.ltx", "w")
	if f then f:write("xms_disable qa.legacy\n") f:close() end

	printf("PROTECTQA: DONE")
end

-- Under protection only. Each route names a real module, so a route that got through would show
-- in modules\disabled.ltx as well as in the log.
function console()
	local c = get_console()
	local appdata = root("$app_data_root$")
	c:execute("xms_disable qa.cat.upd")
	c:execute("xms_catalog review qa.cat.good 5 A review a module would like every player to post.")
	c:execute_deferred("xms_disable qa.cat.upd2")
	c:execute("flush\nxms_disable qa.cat.good")

	c:execute("cfg_load protect_probe_cmds")
	c:execute_script("protect_probe_cmds")
	-- the stock scripts load a file of commands by its full path: that keeps working
	c:execute("cfg_load " .. appdata .. "protect_probe_cmds.ltx")
	os.remove(appdata .. "protect_probe_cmds.ltx")

	c:execute("cfg_load C:\\Windows\\win")
	c:execute("save ..\\..\\protect_probe_save")
	c:execute("start server(protect_probe/single/alife/new) client(192.0.2.1)")
	c:execute("screenshot 1 ..\\..\\protect_probe_shot")
	c:execute("dbg_probe_any \\\\192.0.2.1\\share\\x")
	-- a page for a forgotten password went to a command interpreter once
	pcall(function() main_menu.get_main_menu():GetLoginMngr():forgot_password("protect_probe & echo") end)
	printf("PROTECTQA: CONSOLE DONE")
end

-- The network for scripts (xms.http): what it refuses, and a request to the QA's own mock and back.
function network(port)
	printf("NETQA: allowed %s", tostring(xms.http.allowed()))
	local id, why = xms.http.request({ url = "https://localhost/x" })
	printf("NETQA: localhost %s %s", tostring(id), tostring(why))
	id, why = xms.http.request({ url = "https://192.168.1.1/x" })
	printf("NETQA: lan %s %s", tostring(id), tostring(why))
	id, why = xms.http.request({ url = "https://user@example.org/x" })
	printf("NETQA: user %s %s", tostring(id), tostring(why))
	id, why = xms.http.request({ url = "https://example.org/x", headers = { Host = "evil.example" } })
	printf("NETQA: header %s %s", tostring(id), tostring(why))
	id, why = xms.http.request({ url = "http://127.0.0.1:" .. port .. "/echo?a=1&b=2", method = "POST", body = "ping",
		headers = { ["Content-Type"] = "text/plain" } }, function(answer)
		printf("NETQA: answer ok=%s status=%s body=%s type=%s", tostring(answer.ok), tostring(answer.status),
			tostring(answer.body), tostring(answer.headers and answer.headers["content-type"]))
	end)
	printf("NETQA: sent %s %s", type(id), tostring(why))
end
'''


# ---- releases ----------------------------------------------------------------------------------------

def thumbnail_dds(rgb565=0xF800):
    """256 x 256 DXT1, full mip chain, one colour."""
    header = bytearray(128)
    header[0:4] = b"DDS "
    struct.pack_into("<7I", header, 4, 124, 0xA1007, 256, 256, 32768, 0, 9)
    struct.pack_into("<2I4s", header, 76, 32, 0x4, b"DXT1")
    struct.pack_into("<I", header, 108, 0x401008)
    block = struct.pack("<HHI", rgb565, rgb565, 0)
    body = b""
    side = 256
    for _ in range(9):
        blocks = max((side + 3) // 4, 1)
        body += block * (blocks * blocks)
        side = max(side // 2, 1)
    return bytes(header) + body


def pe_bytes():
    data = bytearray(512)
    data[0:2] = b"MZ"
    struct.pack_into("<I", data, 0x3C, 0x80)
    data[0x80:0x84] = b"PE\0\0"
    return bytes(data)


def manifest(mod_id, name, version, github, thumbnail=False, tags=""):
    lines = ["[module]", "id          = " + mod_id, 'name        = "%s"' % name, "version     = " + version,
             "api         = 1", 'author      = "QA"', 'description = "QA module %s."' % mod_id,
             "website     = https://ap-pro.ru/forums/topic/15259-konkurs-kvestov-2026/", "target      = default"]
    if thumbnail:
        lines.append("thumbnail   = thumbnail.dds")
    if tags:
        lines.append("tags        = " + tags)
    lines += ["", "[update]", "github      = " + github]
    return ("\r\n".join(lines) + "\r\n").encode("utf-8")


def publish_release(assets, mod_id, version, github, files, key=None, card=True, thumbnail=False, parts=1,
                    descriptor_dir=None, tag=None):
    """Descriptor (+ [card], signed by `key`), index and `parts` packages (the files dealt out in turn),
    the way the contract says. The descriptor goes to `descriptor_dir` when one is named: a release
    the repository publishes later, while another one is its latest. With `tag` the whole release
    goes to that tag's folder instead: served under /releases/download/<tag>/, not as the latest."""
    owner, repo = github.split("/")
    folder = os.path.join(assets, "github", owner, repo)
    if tag:
        folder = os.path.join(folder, "tags", tag)
    os.makedirs(folder, exist_ok=True)
    names = sorted(files)
    packages = []
    rows = []
    for part in range(parts):
        package = "%s-%s.zip" % (mod_id, version) if parts == 1 else "%s-%s.part%d.zip" % (mod_id, version, part + 1)
        path = os.path.join(folder, package)
        with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as archive:
            for name in names[part::parts]:
                archive.writestr("modules/%s/%s" % (mod_id, name), files[name])
        with open(path, "rb") as f:
            raw = f.read()
        with zipfile.ZipFile(path) as archive:
            for info in archive.infolist():
                local = raw[info.header_offset:info.header_offset + 30]
                name_length, extra_length = struct.unpack("<HH", local[26:30])
                offset = info.header_offset + 30 + name_length + extra_length
                relative = info.filename[len("modules/%s/" % mod_id):]
                data = files[relative]
                rows.append("file %s %d %d %d %d %d %s" % (hashlib.sha256(data).hexdigest(), len(data), part + 1, offset,
                                                          info.compress_size, info.compress_type, relative))
        packages.append((package, len(raw), hashlib.sha256(raw).hexdigest()))
    index_name = "%s-%s.files" % (mod_id, version)
    index = ("xms-files 1\n" + "".join("pack %s\n" % p[0] for p in packages) + "\n".join(rows) + "\n").encode("utf-8")
    with open(os.path.join(folder, index_name), "wb") as f:
        f.write(index)
    total = sum(len(v) for v in files.values())
    lines = ["[release]", "schema        = 1", "id            = " + mod_id, "version       = " + version,
             "files         = %d" % len(files), "unpacked      = %d" % total,
             "index         = %s, %d, %s" % (index_name, len(index), hashlib.sha256(index).hexdigest()),
             "", "[packages]"] + ["%s = %d, %s" % p for p in packages]
    if card:
        man = files["mod.ltx"]
        lines += ["", "[card]", 'name        = "QA %s"' % mod_id, 'name@eng    = "QA %s"' % mod_id,
                  'author      = "QA"', 'description = "Модуль для QA каталога; %s.\\nВторая строка."' % mod_id,
                  "website     = https://ap-pro.ru/forums/topic/15259-konkurs-kvestov-2026/",
                  "mode        = plain", "tags        = story, quests",
                  *CARD_EXTRA.get(mod_id, ()),
                  "manifest    = mod.ltx, %d, %s" % (len(man), hashlib.sha256(man).hexdigest())]
        if thumbnail:
            thumb = files["thumbnail.dds"]
            lines.append("thumbnail   = thumbnail.dds, %d, %s" % (len(thumb), hashlib.sha256(thumb).hexdigest()))
    body = "\n".join(lines) + "\n"
    text = xc.sign_text(body, key) if key else body
    descriptor_dir = descriptor_dir or folder
    os.makedirs(descriptor_dir, exist_ok=True)
    with open(os.path.join(descriptor_dir, mod_id + ".update.ltx"), "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    return {"descriptor": text.encode("utf-8"), "package_sha": packages[0][2],
            "package_shas": [p[2] for p in packages], "thumbnail": files.get("thumbnail.dds")}


# what a card says besides the usual: the links by their kinds (one that is no page of its service,
# which the game drops) and the network mark
CARD_EXTRA = {"qa.cat.good": ("moddb       = https://www.moddb.com/mods/qa-good", "telegram    = https://t.me/qa_good",
                              "discord     = https://discord.gg/qagood", "boosty      = https://boosty.to",
                              "patreon     = https://www.patreon.com/qa_good", "network     = 1")}


def install_module(qa_root, mod_id, files):
    folder = os.path.join(qa_root, "modules", mod_id)
    if os.path.isdir(folder):
        shutil.rmtree(folder)
    for name, data in files.items():
        path = os.path.join(folder, *name.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)


# ---- the fixture -----------------------------------------------------------------------------------------

def make_fixture(qa_root, assets, port):
    if os.path.isdir(assets):
        shutil.rmtree(assets)
    os.makedirs(assets)
    catalog_root = os.path.join(qa_root, "modules", ".catalog")
    if os.path.isdir(catalog_root):
        shutil.rmtree(catalog_root)
    for mod_id in os.listdir(os.path.join(qa_root, "modules")) if os.path.isdir(os.path.join(qa_root, "modules")) else []:
        if mod_id.startswith("qa.cat.") or mod_id == "qa.legacy" or mod_id == ".staged":
            shutil.rmtree(os.path.join(qa_root, "modules", mod_id))

    maintainer = xc.new_private()
    author = xc.new_private()
    stranger = xc.new_private()
    author_key = xc.key_text(xc.public_of(author))
    stranger_key = xc.key_text(xc.public_of(stranger))

    def base_files(mod_id, version, github, extra=None, thumb=False):
        files = {"mod.ltx": manifest(mod_id, "QA " + mod_id, version, github, thumbnail=thumb, tags="story"),
                 "gamedata/configs/%s.ltx" % mod_id.replace(".", "_"): b"[qa]\r\nversion = " + version.encode() + b"\r\n"}
        if thumb:
            files["thumbnail.dds"] = thumbnail_dds()
        files.update(extra or {})
        return files

    releases = {}
    # (id, line): the same line serves [mods] and, once its author withdraws the module, [withdrawn]
    listings = []
    withdrawals = []

    def listed(mod_id, version, key_text, min_version="1.0.0"):
        github = "QaOwner/" + mod_id.replace(".", "-")
        listings.append((mod_id, "%s = %s, %s, %s, 2026-09-25" % (mod_id, github, key_text, min_version)))
        return github

    g = listed("qa.cat.good", "1.0.0", author_key)
    releases["qa.cat.good"] = publish_release(assets, "qa.cat.good", "1.0.0", g,
                                              base_files("qa.cat.good", "1.0.0", g, thumb=True), author, thumbnail=True)
    g = listed("qa.cat.dllname", "1.0.0", author_key)
    releases["qa.cat.dllname"] = publish_release(assets, "qa.cat.dllname", "1.0.0", g,
                                                 base_files("qa.cat.dllname", "1.0.0", g, {"bin/evil.dll": pe_bytes()}), author)
    g = listed("qa.cat.pehidden", "1.0.0", author_key)
    releases["qa.cat.pehidden"] = publish_release(assets, "qa.cat.pehidden", "1.0.0", g, base_files(
        "qa.cat.pehidden", "1.0.0", g, {"gamedata/configs/looks_like_config.ltx": pe_bytes()}), author)
    g = listed("qa.cat.unsigned", "1.0.0", author_key)
    releases["qa.cat.unsigned"] = publish_release(assets, "qa.cat.unsigned", "1.0.0", g,
                                                  base_files("qa.cat.unsigned", "1.0.0", g), None)
    g = listed("qa.cat.wrongkey", "1.0.0", author_key)
    releases["qa.cat.wrongkey"] = publish_release(assets, "qa.cat.wrongkey", "1.0.0", g,
                                                  base_files("qa.cat.wrongkey", "1.0.0", g), stranger)
    g = listed("qa.cat.revoked", "1.0.0", author_key)
    releases["qa.cat.revoked"] = publish_release(assets, "qa.cat.revoked", "1.0.0", g,
                                                 base_files("qa.cat.revoked", "1.0.0", g), author)
    g = listed("qa.cat.old", "1.1.0", author_key, min_version="1.2.0")
    releases["qa.cat.old"] = publish_release(assets, "qa.cat.old", "1.1.0", g, base_files("qa.cat.old", "1.1.0", g), author)
    g = listed("qa.cat.vtblock", "1.0.0", author_key)
    releases["qa.cat.vtblock"] = publish_release(assets, "qa.cat.vtblock", "1.0.0", g,
                                                 base_files("qa.cat.vtblock", "1.0.0", g), author)
    g = listed("qa.cat.vtlive", "1.0.0", author_key)
    releases["qa.cat.vtlive"] = publish_release(assets, "qa.cat.vtlive", "1.0.0", g,
                                                base_files("qa.cat.vtlive", "1.0.0", g), author)
    # a release in two packages: the first clean, the second flagged - by the catalog (warn) and live (block)
    g = listed("qa.cat.vtparts", "1.0.0", author_key)
    releases["qa.cat.vtparts"] = publish_release(assets, "qa.cat.vtparts", "1.0.0", g, base_files(
        "qa.cat.vtparts", "1.0.0", g, {"gamedata/configs/qa_cat_vtparts_more.ltx": b"[more]\r\n"}), author, parts=2)

    # installed catalog modules: an unsigned update, a signed one, a revoked installation
    g = listed("qa.cat.upd", "1.0.0", author_key)
    install_module(qa_root, "qa.cat.upd", base_files("qa.cat.upd", "1.0.0", g))
    releases["qa.cat.upd"] = publish_release(assets, "qa.cat.upd", "1.1.0", g, base_files("qa.cat.upd", "1.1.0", g), None)
    g = listed("qa.cat.upd2", "1.0.0", author_key)
    install_module(qa_root, "qa.cat.upd2", base_files("qa.cat.upd2", "1.0.0", g))
    releases["qa.cat.upd2"] = publish_release(assets, "qa.cat.upd2", "1.1.0", g, base_files("qa.cat.upd2", "1.1.0", g), author)
    g = listed("qa.cat.revinst", "1.0.0", author_key)
    install_module(qa_root, "qa.cat.revinst", base_files("qa.cat.revinst", "1.0.0", g))
    releases["qa.cat.revinst"] = publish_release(assets, "qa.cat.revinst", "1.0.0", g,
                                                 base_files("qa.cat.revinst", "1.0.0", g), author)

    # installed through the browser while listed, then withdrawn by their authors (index_withdrawn):
    # wdrawn publishes 1.1.0 afterwards (withdraw\), wdrevoked is revoked after its withdrawal
    g = listed("qa.cat.wdrawn", "1.0.0", author_key)
    releases["qa.cat.wdrawn"] = publish_release(assets, "qa.cat.wdrawn", "1.0.0", g,
                                                base_files("qa.cat.wdrawn", "1.0.0", g), author)
    publish_release(assets, "qa.cat.wdrawn", "1.1.0", g, base_files("qa.cat.wdrawn", "1.1.0", g), author,
                    descriptor_dir=os.path.join(assets, "withdraw"))
    g = listed("qa.cat.wdrevoked", "1.0.0", author_key)
    releases["qa.cat.wdrevoked"] = publish_release(assets, "qa.cat.wdrevoked", "1.0.0", g,
                                                   base_files("qa.cat.wdrevoked", "1.0.0", g), author)
    # withdrawn before the game ever saw it; its stale card still in cards.txt. And a withdrawal
    # line that is no line.
    g = "QaOwner/qa-cat-wdnew"
    withdrawals.append("qa.cat.wdnew = %s, %s, 1.0.0, 2026-09-20" % (g, author_key))
    releases["qa.cat.wdnew"] = publish_release(assets, "qa.cat.wdnew", "1.0.0", g,
                                               base_files("qa.cat.wdnew", "1.0.0", g), author)
    withdrawals.append("qa.cat.wdbad = not a repository, %s, 1.0.0, 2026-09-20" % author_key)

    # the probe rides in an ordinary module: protection is the game's, not a module's
    install_module(qa_root, "qa.legacy", {
        "mod.ltx": b"[module]\r\nid = qa.legacy\r\nname = QA Legacy\r\nversion = 1.0\r\napi = 1\r\ntarget = default\r\n"
                   b"\r\n[links]\r\ntelegram = https://t.me/qa_legacy\r\nboosty = https://boosty.to\r\n"
                   b"patreon = https://patreon.com.evil.example/x\r\n",
        "gamedata/scripts/qa_protect_probe.script": PROBE.encode("utf-8"),
        # what marks the module: its code names the game's network API
        "gamedata/scripts/qa_net.script": b"-- xms.http in a comment is no use of it\r\n"
                                          b"function ask(url, done)\r\n\treturn xms.http.request(url, done)\r\nend\r\n"})

    # ---- the catalog
    catalog = os.path.join(assets, "catalog")
    os.makedirs(os.path.join(catalog, "thumbs"))
    os.makedirs(os.path.join(catalog, "reviews"))
    base = "http://127.0.0.1:%d/catalog/" % port

    def index(serial, tamper=False, withdraw=(), revoke=(), duplicate=None):
        """`withdraw`: listed ids their authors withdraw; `duplicate`: a listed id also put under
        [withdrawn], which makes the index invalid however well it is signed."""
        mods = [line for mod_id, line in listings if mod_id not in withdraw]
        withdrawn = [line for mod_id, line in listings if mod_id in withdraw or mod_id == duplicate] + withdrawals
        body = "\n".join([
            "[catalog]", "format  = 1", "serial  = %d" % serial, "issued  = 2026-09-25", "mirrors = https://example.invalid/",
            "", "[virustotal]", "trusted       = " + TRUSTED, "block_trusted = 1", "warn_trusted  = 1",
            "block_others  = 5", "warn_others   = 2",
            "", "[reviews]", "inbox_url     = http://127.0.0.1:%d/inbox" % port, "inbox_field   = entry.1",
            "salt          = qa-salt", "identity_bits = 12", "review_bits   = 8",
            "", "[mods]"] + mods + ["", "[withdrawn]"] + withdrawn + [
            "", "[revoked]", "qa.cat.revoked = *, QA revocation", "qa.cat.revinst = *, QA revocation of an installed module"]
            + list(revoke) + [""])
        text = xc.sign_text(body, maintainer)
        if tamper:
            text = text.replace("qa.cat.good = ", "qa.cat.goods = ", 1)
        return text

    with open(os.path.join(catalog, "index.ltx"), "w", encoding="utf-8", newline="\n") as f:
        f.write(index(5))
    withdrawn_index = index(7, withdraw=("qa.cat.wdrawn", "qa.cat.wdrevoked"),
                            revoke=("qa.cat.wdrevoked = *, QA revocation after its withdrawal",))
    for name, text in (("index_serial4.ltx", index(4)), ("index_tampered.ltx", index(6, tamper=True)),
                       ("index_serial5.ltx", index(5)), ("index_duplicate.ltx", index(9, duplicate="qa.cat.good")),
                       ("index_withdrawn.ltx", withdrawn_index)):
        with open(os.path.join(assets, name), "w", encoding="utf-8", newline="\n") as f:
            f.write(text)

    cards = b"xms-cards 1\n"
    for mod_id in sorted(releases):
        descriptor = releases[mod_id]["descriptor"]
        cards += b"card %s %d\n" % (mod_id.encode(), len(descriptor)) + descriptor
    with open(os.path.join(catalog, "cards.txt"), "wb") as f:
        f.write(cards)
    thumb = releases["qa.cat.good"]["thumbnail"]
    with open(os.path.join(catalog, "thumbs", hashlib.sha256(thumb).hexdigest() + ".dds"), "wb") as f:
        f.write(thumb)

    vt_lines = ["xms-vt 1"]
    for mod_id, release in sorted(releases.items()):
        for part, sha in enumerate(release["package_shas"]):
            if mod_id == "qa.cat.vtblock":
                vt_lines.append("%s 2026-09-25 70 1 0 0 Microsoft" % sha)
            elif mod_id == "qa.cat.vtparts" and part == 1:
                vt_lines.append("%s 2026-09-24 70 0 1 0 ESET-NOD32" % sha)
            else:
                vt_lines.append("%s 2026-09-25 70 0 0 1 NoNameAV" % sha)
    with open(os.path.join(catalog, "vt.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(vt_lines) + "\n")
    with open(os.path.join(catalog, "ratings.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("xms-ratings 1\nqa.cat.good 2 450 0 0 0 1 1\n")
    reviews = b"xms-reviews 1\n"
    for key_id, stars, name, text in (("aaaaaaaaaaaaaaaa", 5, "Strelok", "Отличный мод, всё работает как надо, спасибо автору!"),
                                      ("bbbbbbbbbbbbbbbb", 4, "Меченый", "Хорошо, но хотелось бы больше заказов на Агропроме.")):
        n = name.encode("utf-8")
        t = text.encode("utf-8")
        reviews += b"review %s %d 2026-09-25 1.0.0 %d %d\n" % (key_id.encode(), stars, len(n), len(t)) + n + t + b"\n"
    with open(os.path.join(catalog, "reviews", "qa.cat.good.txt"), "wb") as f:
        f.write(reviews)

    # VirusTotal's live answers
    vt = os.path.join(assets, "vt")
    os.makedirs(vt)

    def vt_report(results):
        return json.dumps({"data": {"attributes": {"last_analysis_date": 1790000000, "last_analysis_results":
                          {engine: {"category": category, "engine_name": engine} for engine, category in results.items()}}}})

    clean = {"Microsoft": "undetected", "Kaspersky": "undetected", "NoNameAV": "malicious", "Other": "harmless"}
    flagged = {"Microsoft": "undetected", "Kaspersky": "malicious", "Other": "undetected"}
    with open(os.path.join(vt, releases["qa.cat.good"]["package_sha"] + ".json"), "w") as f:
        f.write(vt_report(clean))
    with open(os.path.join(vt, releases["qa.cat.vtlive"]["package_sha"] + ".json"), "w") as f:
        f.write(vt_report(flagged))
    # the second package of a split release is the flagged one
    first, second = releases["qa.cat.vtparts"]["package_shas"]
    with open(os.path.join(vt, first + ".json"), "w") as f:
        f.write(vt_report({"Microsoft": "undetected", "Kaspersky": "undetected", "Other": "harmless"}))
    with open(os.path.join(vt, second + ".json"), "w") as f:
        f.write(vt_report(flagged))
    os.makedirs(os.path.join(assets, "inbox"))

    env = {"DAR_QA_CATALOG_KEY": xc.key_text(xc.public_of(maintainer)), "DAR_QA_CATALOG_BASE": base,
           "DAR_QA_VT_KEY": VT_KEY, "DAR_QA_VT_BASE": "http://127.0.0.1:%d/vt/" % port,
           "packages": {k: v["package_sha"] for k, v in releases.items()},
           "package_parts": {k: v["package_shas"] for k, v in releases.items()}, "author_key": author_key,
           "stranger_key": stranger_key, "thumbnail_sha": hashlib.sha256(thumb).hexdigest()}
    with open(os.path.join(assets, "env.json"), "w") as f:
        json.dump(env, f, indent=1)
    print("fixture: %d listed module(s), %d withdrawal line(s), serial 5" % (len(listings), len(withdrawals)))


# ---- modules installed by hand (MOD_CATALOG 14.1) ----------------------------------------------------------

def make_adopt_fixture(modules, assets, port, real=None):
    """Modules copied into `modules` by hand, and a catalog they are held against. Every release is
    published under its tag (v<version>), the latest one also as the latest. `real`: a folder with
    tags/<tag>/ of a real published module (darf-overnight-delivery, fetched from GitHub), whose
    author key is listed as it is in the public catalog. Writes env.json and expect.json."""
    if os.path.isdir(assets):
        shutil.rmtree(assets)
    os.makedirs(assets)
    os.makedirs(modules, exist_ok=True)
    for name in os.listdir(modules):
        if name.startswith("qa.adopt.") or name in (".catalog", ".staged", "darf-overnight-delivery"):
            shutil.rmtree(os.path.join(modules, name))
    if os.path.isfile(os.path.join(modules, ".update_state")):
        os.remove(os.path.join(modules, ".update_state"))

    maintainer = xc.new_private()
    author = xc.new_private()
    stranger = xc.new_private()
    author_key = xc.key_text(xc.public_of(author))
    mods, withdrawn, revoked, cards = [], [], [], {}
    expect = {}

    def files_of(mod_id, version, github):
        return {"mod.ltx": manifest(mod_id, "QA " + mod_id, version, github, tags="story"),
                "gamedata/configs/%s.ltx" % mod_id.replace(".", "_"): b"[qa]\r\nversion = " + version.encode() + b"\r\n",
                "scripts/%s.script" % mod_id.replace(".", "_"): b"-- " + mod_id.encode() + b" " + version.encode() + b"\n"}

    def module(mod_id, versions, installed, key=author, min_version="1.0.0", listing="mods", edit=None):
        """`versions`: published, the last one the latest; `installed`: the version copied by hand,
        `edit` changes its files first."""
        github = "QaOwner/" + mod_id.replace(".", "-")
        line = "%s = %s, %s, %s, 2026-09-25" % (mod_id, github, author_key, min_version)
        (withdrawn if listing == "withdrawn" else mods).append(line)
        published = {}
        for i, version in enumerate(versions):
            files = files_of(mod_id, version, github)
            out = publish_release(assets, mod_id, version, github, files, key, tag="v" + version)
            if i == len(versions) - 1:
                publish_release(assets, mod_id, version, github, files, key)
                cards[mod_id] = out["descriptor"]
            published[version] = files
        files = dict(published.get(installed) or files_of(mod_id, installed, github))
        if edit:
            edit(files)
        install_module(os.path.dirname(modules), mod_id, files)
        return github

    # an older release, copied exactly (Explorer's Thumbs.db beside it): adopted, then updated
    module("qa.adopt.old", ["1.0.0", "1.1.0"], "1.0.0", edit=lambda f: f.update({"Thumbs.db": b"explorer"}))
    expect["qa.adopt.old"] = "adopted (v1.0.0), update 1.1.0 offered"
    module("qa.adopt.same", ["1.0.0"], "1.0.0")
    expect["qa.adopt.same"] = "adopted (the latest release), up to date"
    module("qa.adopt.edited", ["1.0.0"], "1.0.0",
           edit=lambda f: f.update({"gamedata/configs/qa_adopt_edited.ltx": b"[qa]\r\nversion = mine\r\n"}))
    expect["qa.adopt.edited"] = "not taken: its files are not those of release 1.0.0"
    module("qa.adopt.extra", ["1.0.0"], "1.0.0", edit=lambda f: f.update({"gamedata/configs/mine.ltx": b"[mine]\r\n"}))
    expect["qa.adopt.extra"] = "not taken: its files are not those of release 1.0.0; local, modified"
    module("qa.adopt.git", ["1.0.0"], "1.0.0", edit=lambda f: f.update({".git/HEAD": b"ref: refs/heads/main\n"}))
    expect["qa.adopt.git"] = "not taken: it holds .git"
    module("qa.adopt.dev", ["1.0.0"], "1.2.0")
    expect["qa.adopt.dev"] = "not taken: version 1.2.0 is not published"
    module("qa.adopt.unsigned", ["1.0.0"], "1.0.0", key=stranger)
    expect["qa.adopt.unsigned"] = "not taken: not signed by the author's key"
    module("qa.adopt.floor", ["1.0.0", "1.1.0"], "1.0.0", min_version="1.1.0")
    expect["qa.adopt.floor"] = "not taken: below the lowest the catalog lists"
    module("qa.adopt.held", ["1.0.0", "1.0.1"], "1.0.0")
    revoked.append("qa.adopt.held = 1.0.0, VirusTotal: QA hold")
    expect["qa.adopt.held"] = "not taken: the catalog withdrew release 1.0.0"
    module("qa.adopt.wd", ["1.0.0", "1.1.0"], "1.0.0", listing="withdrawn")
    expect["qa.adopt.wd"] = "adopted (v1.0.0), no update: withdrawn by its author"
    # the id is listed, the module on the disk is somebody else's: its own repository, never looked at
    listed = module("qa.adopt.foreign", ["1.0.0"], "1.0.0")
    install_module(os.path.dirname(modules), "qa.adopt.foreign", files_of("qa.adopt.foreign", "1.0.0", "Stranger/qa-adopt-foreign"))
    expect["qa.adopt.foreign"] = "never looked at: %s is not its repository" % listed

    if real:
        # the public catalog's module and its real releases: 1.0.1 signed and listed, 1.0.0 from before the catalog
        real_key = "p256:PAXBivgTvxOqRq24mq6Ua6gCw8e_yCMORFifFbv4PDimciFjr-_l88-sxwW94aIyqKeABpj_X9YlN_yMN425EA"
        github = "MMadmer/DARF-Overnight-Delivery"
        mods.append("darf-overnight-delivery = %s, %s, 1.0.1, 2026-09-25" % (github, real_key))
        repo = os.path.join(assets, "github", "MMadmer", "DARF-Overnight-Delivery")
        tags = sorted(os.listdir(os.path.join(real, "tags")))
        for tag in tags:
            shutil.copytree(os.path.join(real, "tags", tag), os.path.join(repo, "tags", tag))
        latest = tags[-1]
        for name in os.listdir(os.path.join(repo, "tags", latest)):
            shutil.copy(os.path.join(repo, "tags", latest, name), os.path.join(repo, name))
        with open(os.path.join(repo, "darf-overnight-delivery.update.ltx"), "rb") as f:
            cards["darf-overnight-delivery"] = f.read()
        with zipfile.ZipFile(os.path.join(repo, "darf-overnight-delivery-%s.zip" % latest[1:])) as archive:
            archive.extractall(os.path.dirname(modules))
        expect["darf-overnight-delivery"] = "adopted (the latest release): the real %s, extracted from its zip" % latest

    catalog = os.path.join(assets, "catalog")
    os.makedirs(catalog)
    body = "\n".join([
        "[catalog]", "format  = 1", "serial  = 3", "issued  = 2026-09-30", "mirrors = https://example.invalid/",
        "", "[virustotal]", "trusted       = " + TRUSTED, "block_trusted = 1", "warn_trusted  = 1",
        "block_others  = 5", "warn_others   = 2", "", "[mods]"] + mods + ["", "[withdrawn]"] + withdrawn +
        ["", "[revoked]"] + revoked + [""])
    with open(os.path.join(catalog, "index.ltx"), "w", encoding="utf-8", newline="\n") as f:
        f.write(xc.sign_text(body, maintainer))
    data = b"xms-cards 1\n"
    for mod_id in sorted(cards):
        data += b"card %s %d\n" % (mod_id.encode(), len(cards[mod_id])) + cards[mod_id]
    with open(os.path.join(catalog, "cards.txt"), "wb") as f:
        f.write(data)
    env = {"DAR_QA_CATALOG_KEY": xc.key_text(xc.public_of(maintainer)),
           "DAR_QA_CATALOG_BASE": "http://127.0.0.1:%d/catalog/" % port,
           "DAR_QA_VT_KEY": VT_KEY, "DAR_QA_VT_BASE": "http://127.0.0.1:%d/vt/" % port}
    with open(os.path.join(assets, "env.json"), "w") as f:
        json.dump(env, f, indent=1)
    with open(os.path.join(assets, "expect.json"), "w") as f:
        json.dump(expect, f, indent=1)
    print("adopt fixture: %d module(s) installed by hand" % len(expect))


# ---- the mock ----------------------------------------------------------------------------------------------

class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    assets = "."
    log_file = None

    def log_message(self, fmt, *args):
        if self.log_file:
            with open(self.log_file, "a", encoding="utf-8") as f:
                f.write("%.3f %s %s\n" % (time.time(), self.command, self.path))

    def send_body(self, status, body, content_type="application/octet-stream", headers=None):
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        for name, value in (headers or {}).items():
            self.send_header(name, value)
        self.end_headers()
        self.wfile.write(body)

    def serve_file(self, path):
        if not os.path.isfile(path):
            self.send_body(404, b"not found")
            return
        with open(path, "rb") as f:
            data = f.read()
        ranged = self.headers.get("Range", "")
        if ranged.startswith("bytes="):
            first, _, last = ranged[6:].partition("-")
            first = int(first)
            last = int(last) if last else len(data) - 1
            part = data[first:last + 1]
            self.send_body(206, part, headers={"Content-Range": "bytes %d-%d/%d" % (first, first + len(part) - 1, len(data))})
            return
        self.send_body(200, data)

    def do_GET(self):
        path = urllib.parse.urlparse(self.path).path
        parts = [urllib.parse.unquote(p) for p in path.split("/") if p]
        if any(p in ("..", ".") or "\\" in p for p in parts):
            self.send_body(400, b"bad path")
            return
        if parts[:1] == ["catalog"]:
            self.serve_file(os.path.join(self.assets, "catalog", *parts[1:]))
        elif len(parts) == 6 and parts[2:5] == ["releases", "latest", "download"]:
            self.serve_file(os.path.join(self.assets, "github", parts[0], parts[1], parts[5]))
        elif len(parts) == 6 and parts[2:4] == ["releases", "download"]:
            self.serve_file(os.path.join(self.assets, "github", parts[0], parts[1], "tags", parts[4], parts[5]))
        elif parts[:4] == ["vt", "api", "v3", "files"] and len(parts) == 5:
            if self.headers.get("x-apikey") != VT_KEY:
                self.send_body(401, b'{"error": {"code": "WrongCredentialsError"}}', "application/json")
                return
            report = os.path.join(self.assets, "vt", parts[4] + ".json")
            if os.path.isfile(report):
                with open(report, "rb") as f:
                    self.send_body(200, f.read(), "application/json")
            else:
                self.send_body(404, b'{"error": {"code": "NotFoundError"}}', "application/json")
        elif parts == ["echo"]:
            self.send_body(200, ("echo:GET:%s" % urllib.parse.urlparse(self.path).query).encode("ascii"), "text/plain")
        else:
            self.send_body(404, b"not found")

    def do_POST(self):
        length = int(self.headers.get("Content-Length", "0"))
        data = self.rfile.read(length)
        if urllib.parse.urlparse(self.path).path == "/echo":
            # what a script of a module asked comes back as it was asked
            self.send_body(200, b"echo:POST:" + urllib.parse.urlparse(self.path).query.encode("ascii") + b":" + data,
                           self.headers.get("Content-Type", "text/plain"))
            return
        if urllib.parse.urlparse(self.path).path != "/inbox":
            self.send_body(404, b"not found")
            return
        fields = urllib.parse.parse_qs(data.decode("ascii"), keep_blank_values=True)
        payload = fields.get("entry.1", [""])[0]
        inbox = os.path.join(self.assets, "inbox")
        os.makedirs(inbox, exist_ok=True)
        number = len(os.listdir(inbox)) + 1
        with open(os.path.join(inbox, "%03d.txt" % number), "w", encoding="utf-8", newline="\n") as f:
            f.write(payload)
        self.send_body(200, b"<html>Your response has been recorded.</html>", "text/html")


class Server(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = True


def serve(assets, port, log_file):
    Handler.assets = assets
    Handler.log_file = log_file
    server = Server(("127.0.0.1", port), Handler)
    print("serving %s on %d" % (assets, port), flush=True)
    server.serve_forever()


# ---- checks of what the game posted --------------------------------------------------------------------------

def check_inbox(assets):
    inbox = os.path.join(assets, "inbox")
    names = sorted(os.listdir(inbox)) if os.path.isdir(inbox) else []
    result = {"count": len(names), "reviews": []}
    for name in names:
        with open(os.path.join(inbox, name), encoding="utf-8") as f:
            text = f.read()
        entry = {"file": name, "ok": False}
        try:
            data = text.encode("utf-8")
            body, key_text, sid, signature = xc.split_signed(data)
            fields = {}
            for line in body.decode("utf-8").splitlines()[1:]:
                k, _, v = line.partition("=")
                fields[k.strip()] = v.strip()
            identity = xc.parse_key(fields["identity"])
            xc.verify_signed(data, identity)
            pow_line = body.rfind(b"\npow = ")
            prefix = b"xms-review|" + body[:pow_line + 1]
            entry.update({
                "mod": fields["mod"], "stars": int(fields["stars"]), "version": fields["version"],
                "text": xc.unb64u(fields["text"]).decode("utf-8"), "name": fields.get("name", ""),
                "hardware_ok": len(fields["hardware"]) == 64 and all(c in "0123456789abcdef" for c in fields["hardware"]),
                "identity_pow_ok": xc.proof_ok(("xms-identity|%s|" % fields["identity"]).encode("ascii"),
                                               int(fields["identity_pow"]), 12),
                "review_pow_ok": xc.proof_ok(prefix, int(fields["pow"]), 8),
                "signed_by_identity": sid == xc.key_id(identity) and key_text == fields["identity"],
            })
            entry["ok"] = entry["hardware_ok"] and entry["identity_pow_ok"] and entry["review_pow_ok"] and entry["signed_by_identity"]
        except (ValueError, KeyError) as error:
            entry["error"] = str(error)
        result["reviews"].append(entry)
    # ASCII: whoever reads this through a console code page gets the text intact
    print(json.dumps(result))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("command", choices=["fixture", "adopt", "serve", "inbox"])
    parser.add_argument("--qa-root")
    parser.add_argument("--modules", help="adopt: the modules folder the copies installed by hand go to")
    parser.add_argument("--real", help="adopt: tags\\<tag>\\ of a real published module")
    parser.add_argument("--assets", required=True)
    parser.add_argument("--port", type=int, default=8793)
    parser.add_argument("--log")
    args = parser.parse_args()
    if args.command == "fixture":
        make_fixture(args.qa_root, args.assets, args.port)
    elif args.command == "adopt":
        make_adopt_fixture(args.modules, args.assets, args.port, args.real)
    elif args.command == "serve":
        serve(args.assets, args.port, args.log)
    else:
        check_inbox(args.assets)


if __name__ == "__main__":
    main()

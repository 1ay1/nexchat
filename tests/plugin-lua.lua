-- SPDX-License-Identifier: MIT
-- Every function of the Lua API, called: what isn't as it should be is a "FAIL"
-- line in the file $LUATEST_OUT. tests/plugin-lua.py loads it and looks at the
-- screen and the server.

local out = assert(io.open(os.getenv("LUATEST_OUT"), "a"))
local function note(text) out:write(text, "\n") out:flush() end
local function check(cond, what) note((cond and "ok " or "FAIL ") .. what) end
local function is(got, want, what)
	check(got == want, what .. (got == want and "" or ": " .. tostring(got) .. ", not " .. tostring(want)))
end
local function fails(what, with, f, ...)
	local ok, err = pcall(f, ...)
	check(not ok and tostring(err):find(with, 1, true), what .. (ok and ": no error" or ": " .. tostring(err)))
end

check(hexchat == nexchat and hexchat, "hexchat and nexchat are one")
fails("pluginprefs before register", "before registering", function() return hexchat.pluginprefs.x end)
hexchat.register("luatest", "1.5", "tests the Lua API")
fails("register twice", "already registered as 'luatest'", hexchat.register, "again", "1", "")

is(hexchat.PRI_HIGHEST, 127, "PRI_HIGHEST")
is(hexchat.PRI_HIGH, 64, "PRI_HIGH")
is(hexchat.PRI_NORM, 0, "PRI_NORM")
is(hexchat.PRI_LOW, -64, "PRI_LOW")
is(hexchat.PRI_LOWEST, -128, "PRI_LOWEST")
is(hexchat.EAT_NONE, 0, "EAT_NONE")
is(hexchat.EAT_HEXCHAT, 1, "EAT_HEXCHAT")
is(hexchat.EAT_PLUGIN, 2, "EAT_PLUGIN")
is(hexchat.EAT_ALL, 3, "EAT_ALL")

local tests = {}

function tests.asking()
	is(hexchat.nickcmp("Alice", "aLICE"), 0, "nickcmp, the same")
	check(hexchat.nickcmp("alice", "bob") ~= 0, "nickcmp, others")
	is(hexchat.strip("\00304red\003 \002bold\002"), "red bold", "strip")
	is(hexchat.strip("\00304red\003 \002bold\002", true), "\00304red\003 bold", "strip, colours stay")
	is(hexchat.strip("\00304red\003 \002bold\002", false, true), "red \002bold\002", "strip, attributes stay")
	is(hexchat.get_info("channel"), "#demo", "get_info channel")
	check(#hexchat.get_info("version") > 0, "get_info version")
	check(#hexchat.get_info("nick") > 0, "get_info nick")
	check(io.open(hexchat.get_info("configdir") .. "/addons/plugin-lua.lua"), "get_info configdir")
	is(hexchat.get_info("no such thing"), nil, "get_info of nothing")
	is(type(hexchat.prefs.irc_nick1), "string", "prefs, a string")
	is(type(hexchat.prefs.text_max_lines), "number", "prefs, a number")
	is(type(hexchat.prefs.irc_logging), "boolean", "prefs, a boolean")
	is(hexchat.prefs.no_such_setting, nil, "prefs, none")
	fails("prefs are read-only", "read-only", function() hexchat.prefs.irc_nick1 = "x" end)
	is(hexchat.props.channel, "#demo", "props, a string")
	is(hexchat.props.type, 2, "props, a number")
	check(hexchat.props.context == hexchat.get_context(), "props, a context")
	is(hexchat.props.nothing, nil, "props, none")
	fails("props are read-only", "read-only", function() hexchat.props.type = 1 end)
end

function tests.lists()
	local nicks, kind, context = {}, nil, nil
	for user in hexchat.iterate("users") do nicks[user.nick] = user.prefix or "" end
	is(nicks.alice, "@", "users: alice is an op")
	is(nicks.erin ~= nil, true, "users: erin is there")
	for c in hexchat.iterate("channels") do
		if c.channel == "#demo" then kind, context = c.type, c.context end
	end
	is(kind, 2, "channels: #demo")
	check(context == hexchat.get_context(), "channels: its context")
	for _, name in ipairs {"dcc", "ignore", "notify"} do
		check(pcall(function() for _ in hexchat.iterate(name) do end end), name .. " can be gone through")
	end
	for c in hexchat.iterate("channels") do
		is(c.nothing, nil, "a field there isn't")
		fails("a list is read-only", "read-only", function() c.type = 1 end)
		break
	end
	fails("iterate a list there isn't", "invalid list name", hexchat.iterate, "nonsense")
end

function tests.contexts()
	local here = hexchat.get_context()
	check(here == hexchat.find_context(nil, "#demo"), "find_context, and ==")
	is(hexchat.find_context(nil, "#nowhere"), nil, "find_context of nothing")
	is(hexchat.set_context(here), true, "set_context")
	is(here:set(), true, "context:set")
	is(here:get_info("channel"), "#demo", "context:get_info")
	is(here:nickcmp("A", "a"), 0, "context:nickcmp")
	check(here:find_context(nil, "#demo") == here, "context:find_context")
	local n = 0
	for _ in here:iterate("users") do n = n + 1 end
	check(n > 5, "context:iterate")
	here:print("context", "print", 1, true, nil)
	here:command("say context command")
	here:emit_print("Channel Message", "ctxnick", "context emit", "@")
	local attrs = hexchat.attrs()
	attrs.server_time_utc = 86400
	here:emit_print_attrs(attrs, "Channel Message", "ctxnick", "context attrs", "@")
end

function tests.prefs()
	local p = hexchat.pluginprefs
	p.text = "some text"
	p.number = 42
	p.minus = -1
	p.gone = "x"
	p.gone = nil
	is(p.text, "some text", "pluginprefs, a string")
	is(p.number, 42, "pluginprefs, a number")
	is(p.minus, -1, "pluginprefs, -1")
	is(p.gone, nil, "pluginprefs, deleted")
	local all = {}
	for k, v in pairs(p) do all[k] = v end
	is(all.text, "some text", "pairs(pluginprefs), a string")
	is(all.number, 42, "pairs(pluginprefs), a number")
	is(all.gone, nil, "pairs(pluginprefs), deleted")
	fails("pluginprefs of a table", "expected string, number, or nil", function() p.x = {} end)
	check(io.open(hexchat.get_info("configdir") .. "/addon_luatest.conf"), "pluginprefs are in the script's own file")
end

function tests.printing()
	local seen, when = {}, nil
	local a = hexchat.hook_print("Channel Message", function(word)
		seen[#seen + 1] = hexchat.strip(word[1]) .. "/" .. word[2]
		if word[2] == "eaten" then return hexchat.EAT_ALL end
	end)
	local b = hexchat.hook_print_attrs("Channel Message", function(word, attrs)
		when = attrs.server_time_utc
		is(attrs.nothing, nil, "attrs, a field there isn't")
	end, hexchat.PRI_LOW)
	hexchat.emit_print("Channel Message", "luanick", "shown by lua")
	hexchat.emit_print("Channel Message", "luanick", "eaten")
	is(table.concat(seen, " "), "luanick/shown by lua luanick/eaten", "emit_print and hook_print")
	local attrs = hexchat.attrs()
	attrs.server_time_utc = 1000000000
	is(attrs.server_time_utc, 1000000000, "attrs")
	hexchat.emit_print_attrs(attrs, "Channel Message", "luanick", "long ago")
	is(when, 1000000000, "emit_print_attrs and hook_print_attrs")
	hexchat.unhook(a)
	b:unhook()
	hexchat.emit_print("Channel Message", "luanick", "after unhook")
	is(#seen, 3, "unhook")
	fails("unhook twice", "already unhooked", hexchat.unhook, a)
	fails("unhook what isn't a hook", "hook expected", hexchat.unhook, 1)
	print("print is", "hexchat.print", 7)
end

function tests.sending()
	hexchat.command("say from lua")
	hexchat.send_modes({"alice", "bob", "erin"}, "+v", 2)
	fails("send_modes, a bad mode", "sign followed by a mode letter", hexchat.send_modes, {"a"}, "voice")
	fails("send_modes, not names", "array of strings", hexchat.send_modes, {{}}, "+v")
	local ticks = 0
	hexchat.hook_timer(20, function()
		ticks = ticks + 1
		if ticks < 3 then return true end
		hexchat.command("say ticked " .. ticks)
	end)
	local mine
	mine = hexchat.hook_timer(20, function()
		mine:unhook()
		note("ok a timer that unhooks itself")
		return true
	end)
	hexchat.hook_timer(20, function() error("timer trouble") end)
	-- another in its place, often where the first one was in memory: it isn't the one that ended
	local other
	other = hexchat.hook_timer(20, function()
		other:unhook()
		other = hexchat.hook_timer(20, function() note("FAIL an unhooked timer") return true end)
		hexchat.hook_timer(1, function()
			other:unhook()
			note("ok a timer hooked by one that ended")
		end)
	end)
end

-- /luatest NAME: from within a callback, as scripts do
hexchat.hook_command("luatest", function(word, eol)
	local ok, err = pcall(tests[word[2]])
	check(ok, word[2] .. " ran to its end" .. (ok and "" or ": " .. tostring(err)))
	note("done " .. word[2])
	return hexchat.EAT_ALL
end, "Usage: /LUATEST, for the test")

hexchat.hook_command("luawords", function(word, eol)
	is(#word, 4, "words")
	is(word[2] .. "|" .. word[3] .. "|" .. word[4], "one|two words|three", "words, quoted")
	is(#eol, 4, "word_eol")
	check(eol[4] == "three", "word_eol, the last")
	note("done words")
	return hexchat.EAT_ALL
end)

-- the higher priority is asked first, and can keep it from the others
hexchat.hook_command("luapri", function() note("FAIL the lower priority heard of it") end, nil, hexchat.PRI_LOW)
hexchat.hook_command("luapri", function() note("done pri") return hexchat.EAT_ALL end, nil, hexchat.PRI_HIGH)

hexchat.hook_command("luaerror", function() error("command trouble") end)
hexchat.hook_command("luainner", function() return hexchat.EAT_ALL end)
hexchat.hook_command("luaunload", function()
	hexchat.command("lua unload plugin-lua.lua") -- while it runs: later
	hexchat.command("luainner") -- and that one's end isn't later enough
	note("ok still here after unloading itself")
	return hexchat.EAT_ALL
end)

-- what's typed
hexchat.hook_command("", function(word, eol)
	if eol[1] == "swallow this" then return hexchat.EAT_ALL end
end)

hexchat.hook_server("PRIVMSG", function(word, eol)
	if eol[4] == ":lua eats" then return hexchat.EAT_ALL end
	if eol[4] == ":lua keeps" then is(word[1] .. " " .. word[3], ":eve!e@h #demo", "hook_server") note("done server") end
end)
local raw
raw = hexchat.hook_server_attrs(nil, function(word, eol, attrs)
	if word[2] ~= "PRIVMSG" then return end
	is(type(attrs.server_time_utc), "number", "hook_server_attrs, all lines")
	raw:unhook() -- in its own callback
end)
hexchat.hook_server("RAW LINE", function() end, hexchat.PRI_LOWEST)

hexchat.hook_unload(function() note("done unload") end)
hexchat.hook_unload(function() error("unload trouble") end)
hexchat.hook_unload(function() note("FAIL an unhooked unload hook") end):unhook()

note("done loading")

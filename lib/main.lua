#!/usr/bin/env lua5.3
----------------------------------------------------------------------
-- main.lua  –  Kitsu Hybrid Engine Entry Point (Lua + C/C++)
----------------------------------------------------------------------

local script_source = debug.getinfo(1, "S").source:match("^@?(.*)$")
local script_dir = script_source and script_source:match("(.*)/[^/]+")
local detected_base = nil
if script_dir then
    detected_base = script_dir:match("(.*)/lib") or script_dir
end
local base_dir = os.getenv("KITSU_DIR") or os.getenv("KITSU_ROOT") or os.getenv("QWEN_WIDGET_DIR") or os.getenv("QWEN_WIDGET_ROOT") or detected_base or "/opt/kitsu"
local lib_dir  = base_dir .. "/lib"

-- Prepend local lib/ and root to package.path and package.cpath
package.path  = lib_dir .. "/?.lua;" .. base_dir .. "/?.lua;" .. package.path
package.cpath = lib_dir .. "/?.so;" .. base_dir .. "/?.so;" .. package.cpath

local ok, lgi = pcall(require, "lgi")
if not ok then
    io.stderr:write("[kitsu] FATAL: cannot load LGI bindings.\n")
    io.stderr:write("  Error: " .. tostring(lgi) .. "\n")
    os.exit(1)
end

local Gtk  = lgi.require("Gtk", "3.0")
local GLib = lgi.GLib

local config = require("config")
config.BASE_DIR   = base_dir
config.ASSETS_DIR = base_dir .. "/assets"
config.AVATAR     = config.ASSETS_DIR .. "/avatar.jpg"

local ok_native, qwen_native = pcall(require, "qwen_native")
local native_ver = (ok_native and qwen_native and qwen_native.VERSION) or "fallback-lua"

local ai_engine = require("ai_engine")
local widget    = require("widget")
local theme_mgr = require("theme_manager")

-- 1. Resolver tema, modo y carpeta PNG (CLI > ENV > Config > default)
local cli_theme = nil
local cli_mode = nil
local cli_assistant_dir = nil
local function normalize_mode(val)
    if not val then return nil end
    local s = tostring(val):lower()
    if s == "assistant" or s == "asistente" or s == "png" or s == "mascot" then
        return "assistant"
    elseif s == "widget" or s == "compact" then
        return "widget"
    end
    return nil
end

if arg and type(arg) == "table" then
    local i = 1
    while i <= #arg do
        local a = arg[i]
        if a == "--theme" and arg[i + 1] then
            cli_theme = arg[i + 1]
            i = i + 1
        elseif a:match("^%-%-theme=(.+)$") then
            cli_theme = a:match("^%-%-theme=(.+)$")
        elseif (a == "--mode" or a == "-m") and arg[i + 1] then
            cli_mode = normalize_mode(arg[i + 1])
            i = i + 1
        elseif a:match("^%-%-mode=(.+)$") then
            cli_mode = normalize_mode(a:match("^%-%-mode=(.+)$"))
        elseif a == "--assistant-dir" and arg[i + 1] then
            cli_assistant_dir = arg[i + 1]
            i = i + 1
        elseif a:match("^%-%-assistant%-dir=(.+)$") then
            cli_assistant_dir = a:match("^%-%-assistant%-dir=(.+)$")
        end
        i = i + 1
    end
end

local env_mode = normalize_mode(os.getenv("KITSU_MODE"))
if cli_mode then
    config.display_mode = cli_mode
elseif env_mode then
    config.display_mode = env_mode
elseif config.display_mode ~= "assistant" then
    config.display_mode = "widget"
end

local env_adir = os.getenv("KITSU_ASSISTANT_DIR")
if cli_assistant_dir and #cli_assistant_dir > 0 then
    config.assistant_dir = cli_assistant_dir
elseif env_adir and #env_adir > 0 then
    config.assistant_dir = env_adir
end

Gtk.init()
pcall(os.setlocale, "C", "numeric")

pcall(function()
    local s = Gtk.Settings.get_default()
    if s then
        s.gtk_application_prefer_dark_theme = (config.theme_mode ~= "light")
    end
end)

local active_theme = cli_theme or os.getenv("KITSU_THEME") or config.theme or "default"
local ok_th, th_msg = theme_mgr.apply_theme(active_theme)
if not ok_th then
    io.stderr:write(string.format("[kitsu] WARN: No se pudo aplicar tema '%s': %s\n", active_theme, tostring(th_msg)))
end

io.stderr:write(string.format(
    "[kitsu] Starting Kitsu Hybrid Engine (%s) | Mode=%s | Theme=%s | Chat=%s | Grammar=%s\n",
    native_ver,
    config.display_mode or "widget",
    theme_mgr.active_theme_id or "default",
    config.chat_model or "LFM3-1.7B-Q4_K_M.gguf",
    config.grammar_model or "LFM3-1.7B-Q4_K_M.gguf"
))
io.stderr:write("[kitsu] Base dir: " .. base_dir .. "\n")

widget.build()
widget.start()

-- Ensure clean shutdown of embedded llama.cpp on exit
GLib.unix_signal_add(GLib.PRIORITY_DEFAULT, 15, function()
    ai_engine.stop_local()
    Gtk.main_quit()
    return false
end)
GLib.unix_signal_add(GLib.PRIORITY_DEFAULT, 2, function()
    ai_engine.stop_local()
    Gtk.main_quit()
    return false
end)

Gtk.main()

ai_engine.stop_local()
io.stderr:write("[kitsu-widget] Exited cleanly.\n")

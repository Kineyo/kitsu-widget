----------------------------------------------------------------------
-- lib/skills/app_launch.lua  –  Lanzador de Aplicaciones (Cero Emojis)
----------------------------------------------------------------------
local lgi = require("lgi")
local Gio = lgi.Gio

local skill = {
    name = "app_launch",
    description = "Lanza aplicaciones de escritorio (navegador, terminal, youtube music, spotify, archivos).",
    params = { app = "nombre de la aplicacion" },
}

local function launch_candidates(candidates, idx, on_done)
    if idx > #candidates then
        on_done(false)
        return
    end
    local ok, sub = pcall(Gio.Subprocess.new, candidates[idx],
        Gio.SubprocessFlags.STDOUT_SILENCE + Gio.SubprocessFlags.STDERR_SILENCE)
    if ok and sub then
        on_done(true)
        return
    end
    launch_candidates(candidates, idx + 1, on_done)
end

function skill.run(args, callback)
    local app = type(args) == "table" and (args.app or args.name) or tostring(args)
    if not app or #app == 0 then
        callback(false, "Aplicacion no especificada")
        return
    end

    local app_map = {
        ["musica"]        = { { "youtube-music-desktop-app" }, { "youtube-music" }, { "spotify" } },
        ["youtube music"] = { { "youtube-music-desktop-app" }, { "youtube-music" }, { "xdg-open", "https://music.youtube.com" } },
        ["spotify"]       = { { "spotify" }, { "flatpak", "run", "com.spotify.Client" } },
        ["navegador"]     = { { "xdg-open", "https://www.google.com" } },
        ["terminal"]      = { { "cosmic-term" }, { "gnome-terminal" }, { "xterm" } },
        ["archivos"]      = { { "cosmic-files" }, { "nautilus" } },
        ["calculadora"]   = { { "gnome-calculator" }, { "calc" } },
        ["editor"]        = { { "gedit" }, { "code" } },
    }

    local candidates = app_map[app:lower()]
    if not candidates then
        local safe_app = app:gsub("[^%w%-%_%.]", "")
        if #safe_app == 0 then
            callback(false, "Nombre de aplicacion invalido")
            return
        end
        candidates = { { "gtk-launch", safe_app }, { safe_app } }
    end

    launch_candidates(candidates, 1, function(ok)
        if ok then
            callback(true, string.format("[Sistema] Aplicacion iniciada: **%s**", app))
        else
            callback(false, string.format("[Sistema] No se encontro ejecutable para: **%s**", app))
        end
    end)
end

return skill

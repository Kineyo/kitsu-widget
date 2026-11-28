----------------------------------------------------------------------
-- lib/skills/screenshot.lua  –  Captura de Pantalla (Cero Emojis)
----------------------------------------------------------------------
local lgi  = require("lgi")
local Gio  = lgi.Gio
local GLib = lgi.GLib

local skill = {
    name = "screenshot",
    description = "Toma una captura de pantalla del escritorio y la guarda en disco.",
    params = {},
}

function skill.run(args, callback)
    local _ = args
    local pics = GLib.get_user_special_dir(GLib.UserDirectory.DIRECTORY_PICTURES)
    if not pics or #pics == 0 then
        local home = os.getenv("HOME") or os.getenv("USERPROFILE") or "."
        pics = home .. "/Pictures"
    end
    local dir = pics .. "/Capturas"
    GLib.mkdir_with_parents(dir, 493) -- 0755
    local path = dir .. "/captura_" .. os.date("%Y%m%d_%H%M%S") .. ".png"

    local cmds = {
        { "grim", path },
        { "maim", path },
        { "gnome-screenshot", "-f", path },
        { "import", "-window", "root", path },
    }

    local function try_idx(i)
        if i > #cmds then
            callback(false, "[Aviso] No se pudo tomar la captura (instala grim, maim o gnome-screenshot).")
            return
        end
        local ok_s, sub = pcall(Gio.Subprocess.new, cmds[i], Gio.SubprocessFlags.STDERR_SILENCE)
        if not ok_s or not sub then
            try_idx(i + 1)
            return
        end
        sub:wait_async(nil, function(p, res)
            local ok_w = pcall(function() return p:wait_check_finish(res) end)
            if ok_w then
                callback(true, string.format("[Captura] Guardada en:\n`%s`", path))
            else
                try_idx(i + 1)
            end
        end)
    end

    try_idx(1)
end

return skill

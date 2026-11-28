----------------------------------------------------------------------
-- theme_downloader.lua  –  Descargador Asíncrono y Seguro de Temas
--                          Descarga paquetes de temas (.zip) y los
--                          descomprime en ~/.config/kitsu/themes/<id>
--                          sin bloquear el bucle de eventos de GTK3
--                          y sin interpolación de comandos shell.
----------------------------------------------------------------------
local lgi  = require("lgi")
local GLib = lgi.require("GLib", "2.0")
local Gio  = lgi.require("Gio", "2.0")

local M = {}

--- Obtiene el directorio base de temas del usuario
function M.get_user_themes_dir()
    local home = os.getenv("HOME") or os.getenv("USERPROFILE") or "."
    return home .. "/.config/kitsu/themes"
end

--- Descarga y descomprime un tema .zip de forma asíncrona y segura
-- @param theme_id string: Identificador único del tema (ej. "cyberpunk", "navi_lain")
-- @param zip_url string: URL directa al archivo .zip (ej. GitHub Releases o CDN)
-- @param callback function(success, message, dest_dir): Función ejecutada al finalizar
function M.download_and_install(theme_id, zip_url, callback)
    if not theme_id or type(theme_id) ~= "string" or #theme_id == 0 then
        if callback then callback(false, "ID de tema no válido") end
        return
    end

    if not zip_url or type(zip_url) ~= "string" or not zip_url:match("^https?://") then
        if callback then callback(false, "URL de descarga inválida: debe comenzar con http:// o https://") end
        return
    end

    -- Sanitizar estrictamente el ID del tema (solo alfanuméricos, guiones y guiones bajos)
    local safe_id = theme_id:gsub("[^%w%-_]", "")
    if #safe_id == 0 then safe_id = "custom_theme" end

    local user_themes_dir = M.get_user_themes_dir()
    local dest_dir = user_themes_dir .. "/" .. safe_id
    GLib.mkdir_with_parents(dest_dir, 493) -- 0755

    local tmp_base = os.getenv("XDG_RUNTIME_DIR") or ((os.getenv("HOME") or ".") .. "/.cache/kitsu/tmp")
    GLib.mkdir_with_parents(tmp_base, 448) -- 0700
    local tmp_zip = string.format("%s/kitsu_theme_%s_%d_%d.zip",
        tmp_base, safe_id, math.floor(GLib.get_real_time()), math.floor(GLib.get_monotonic_time() % 1000000))

    -- Paso 1: Descarga segura con curl usando argumentos directos (sin shell)
    local curl_argv = { "curl", "-fsSL", "--max-time", "60", zip_url, "-o", tmp_zip }
    local ok_c, curl_proc = pcall(Gio.Subprocess.new, curl_argv, Gio.SubprocessFlags.NONE)
    if not ok_c or not curl_proc then
        if callback then callback(false, "No se pudo iniciar el proceso de descarga curl") end
        return
    end

    curl_proc:wait_async(nil, function(p, res)
        pcall(function() return p:wait_finish(res) end)
        local curl_success = pcall(function() return p:get_successful() end) and p:get_successful()

        if not curl_success then
            os.remove(tmp_zip)
            if callback then
                callback(false, "Error al descargar el paquete de tema desde " .. zip_url)
            end
            return
        end

        -- Paso 2a: Validar todas las rutas en crudo con unzip -Z1 (inmune a formatos Unix/DOS)
        local function abort_zip(msg)
            os.remove(tmp_zip)
            if callback then callback(false, msg) end
        end

        local ok_raw, raw_proc = pcall(Gio.Subprocess.new,
            { "unzip", "-Z1", tmp_zip },
            Gio.SubprocessFlags.STDOUT_PIPE + Gio.SubprocessFlags.STDERR_SILENCE)
        if not ok_raw or not raw_proc then
            abort_zip("No se pudo listar el contenido del paquete de tema")
            return
        end

        raw_proc:communicate_utf8_async(nil, nil, function(rp, r_res)
            local ok_rs, raw_out = pcall(function() return rp:communicate_utf8_finish(r_res) end)
            local raw_ok = pcall(function() return rp:get_successful() end) and rp:get_successful()
            if not ok_rs or not raw_ok or not raw_out then
                abort_zip("Archivo ZIP de tema corrupto o invalido")
                return
            end

            for entry in raw_out:gmatch("[^\r\n]+") do
                if entry:sub(1, 1) == "/" or entry:find("\\", 1, true)
                   or entry:find(":", 1, true) or entry == ".."
                   or entry:find("^%.%./") or entry:find("/%.%./") or entry:find("/%.%.$") then
                    abort_zip("Paquete de tema rechazado por ruta insegura")
                    return
                end
            end

            -- Paso 2b: Rechazar symlinks con unzip -Zl
            local ok_l, list_proc = pcall(Gio.Subprocess.new,
                { "unzip", "-Zl", tmp_zip },
                Gio.SubprocessFlags.STDOUT_PIPE + Gio.SubprocessFlags.STDERR_SILENCE)
            if not ok_l or not list_proc then
                abort_zip("No se pudo inspeccionar los atributos del paquete de tema")
                return
            end

            list_proc:communicate_utf8_async(nil, nil, function(lp, l_res)
                local ok_ls, list_out = pcall(function() return lp:communicate_utf8_finish(l_res) end)
                local list_ok = pcall(function() return lp:get_successful() end) and lp:get_successful()
                if not ok_ls or not list_ok or not list_out then
                    abort_zip("No se pudieron leer los atributos del ZIP")
                    return
                end

                for line in list_out:gmatch("[^\r\n]+") do
                    if line:match("^l[%-%w]+%s") then
                        abort_zip("Paquete de tema rechazado por symlink inseguro")
                        return
                    end
                end

                -- Paso 3: Descompresion segura con unzip usando argumentos directos
                local unzip_argv = { "unzip", "-qo", tmp_zip, "-d", dest_dir }
                local ok_u, unzip_proc = pcall(Gio.Subprocess.new, unzip_argv, Gio.SubprocessFlags.NONE)
                if not ok_u or not unzip_proc then
                    abort_zip("No se pudo iniciar la descompresion unzip")
                    return
                end

                unzip_proc:wait_async(nil, function(u, u_res)
                    pcall(function() return u:wait_finish(u_res) end)
                    local unzip_success = pcall(function() return u:get_successful() end) and u:get_successful()
                    os.remove(tmp_zip)

                    if unzip_success then
                        if callback then
                            callback(true, "Tema '" .. safe_id .. "' instalado con exito en " .. dest_dir, dest_dir)
                        end
                    else
                        if callback then
                            callback(false, "Error al descomprimir el archivo de tema")
                        end
                    end
                end)
            end)
        end)
    end)
end

return M

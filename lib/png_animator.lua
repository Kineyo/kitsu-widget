----------------------------------------------------------------------
-- png_animator.lua  –  Motor optimizado de animaciones PNG transparentes
--                      para el Asistente Kitsu (Lua 5.3 + GTK3/Cairo).
--                      Soporta estados contextuales (Música, Video,
--                      Estático, Collab, Música+Code, Code), parpadeo
--                      natural (3-4s), animación de habla al responder,
--                      y estados especiales: arrastre, caída y caminata.
--                      Consumo mínimo de CPU y latencia ultrabaja.
----------------------------------------------------------------------
local lgi       = require("lgi")
local Gdk       = lgi.require("Gdk", "3.0")
local GdkPixbuf = lgi.GdkPixbuf
local GLib      = lgi.GLib
local cairo     = lgi.cairo

local config = require("config")
local utils  = require("utils")

local ok_json, json = pcall(require, "json")
if not ok_json then json = nil end

local png_animator = {}

local MAX_FRAMES = 16

-- Lista de todos los estados reconocidos por el motor
local ALL_STATES = {
    -- Estados principales del usuario
    "music",
    "video",
    "idle_static",
    "collab_laptop",
    "collab_phone",
    "collab_book",
    "music_coding",
    "coding",
    -- Estados especiales de interacción física
    "dragged",
    "falling",
    "walking",
    -- Compatibilidad con estados heredados
    "idle",
    "hover",
    "chatting",
    "thinking",
    "grammar",
    "error",
}

-- Mapeo de alias y nombres de archivo alternativos
local STATE_FILENAMES = {
    music         = { "1_music", "music", "1_music_0" },
    video         = { "2_video", "video", "2_video_0" },
    idle_static   = { "4_static", "idle_static", "static", "idle" },
    collab_laptop = { "5_1_collab_laptop", "collab_laptop", "collab" },
    collab_phone  = { "5_2_collab_phone", "collab_phone" },
    collab_book   = { "5_3_collab_book", "collab_book" },
    music_coding  = { "6_music_coding", "music_coding" },
    coding        = { "7_coding", "coding" },
    dragged       = { "dragged", "drag", "lifted" },
    falling       = { "falling", "fall", "drop" },
    walking       = { "walking", "walk", "walk_cycle" },
    idle          = { "idle", "4_static" },
    hover         = { "hover" },
    chatting      = { "chatting", "talking" },
    thinking      = { "thinking" },
    grammar       = { "grammar" },
    error         = { "error" },
}

local BLINK_FILENAMES = {
    music        = { "1_1_music_blink", "music_blink" },
    video        = { "2_1_video_blink", "video_blink" },
    idle_static  = { "4_1_static_blink", "idle_static_blink", "static_blink", "idle_blink", "blink" },
    music_coding = { "6_1_music_coding_blink", "music_coding_blink" },
    coding       = { "7_1_coding_blink", "coding_blink" },
    idle         = { "idle_blink", "blink", "4_1_static_blink" },
}

local TALKING_FILENAMES = {
    music        = { "1_2_music_talking", "music_talking" },
    video        = { "2_2_video_talking", "video_talking" },
    music_coding = { "6_2_music_coding_talking", "music_coding_talking" },
    coding       = { "7_2_coding_talking", "coding_talking" },
    chatting     = { "chatting_talking", "talking", "chatting" },
}

local DEFAULT_DURATIONS = {
    music         = 180,
    video         = 300,
    idle_static   = 450,
    collab_laptop = 350,
    collab_phone  = 350,
    collab_book   = 450,
    music_coding  = 180,
    coding        = 220,
    dragged       = 140,
    falling       = 100,
    walking       = 120,
    idle          = 420,
    hover         = 280,
    chatting      = 120,
    thinking      = 280,
    grammar       = 240,
    error         = 260,
}

local seqs = {}
local blinks = {}
local talkings = {}
local active_dir = nil
local current_size = 76

local function is_dir(path)
    if not path or #path == 0 then return false end
    return GLib.file_test(path, GLib.FileTest.IS_DIR)
end

local function is_file(path)
    if not path or #path == 0 then return false end
    return GLib.file_test(path, GLib.FileTest.IS_REGULAR)
end

local function get_candidate_dirs()
    local home = os.getenv("HOME") or "."
    local xdg = os.getenv("XDG_CONFIG_HOME")
    local raw = {}
    local env_states = os.getenv("KITSU_STATES_DIR")
    if env_states then table.insert(raw, env_states) end
    table.insert(raw, (config.BASE_DIR or ".") .. "/assets/states")
    table.insert(raw, "./assets/states")
    local env_asst = os.getenv("KITSU_ASSISTANT_DIR")
    if env_asst then table.insert(raw, env_asst) end
    if config.assistant_dir then table.insert(raw, config.assistant_dir) end
    if xdg and #xdg > 0 then
        table.insert(raw, xdg .. "/kitsu/states")
        table.insert(raw, xdg .. "/kitsu/assistant")
    else
        table.insert(raw, home .. "/.config/kitsu/states")
        table.insert(raw, home .. "/.config/kitsu/assistant")
    end
    table.insert(raw, (config.BASE_DIR or ".") .. "/assets/assistant")
    table.insert(raw, "./assets/assistant")

    local out = {}
    local seen = {}
    for _, d in ipairs(raw) do
        if d and #d > 0 and not seen[d] then
            seen[d] = true
            table.insert(out, d)
        end
    end
    return out
end

local function scale_pixbuf_aspect(pb, target_size)
    if not pb then return nil end
    local w = math.max(1, pb:get_width())
    local h = math.max(1, pb:get_height())
    local scale = math.min(target_size / w, target_size / h)
    local dw = math.max(1, math.floor(w * scale + 0.5))
    local dh = math.max(1, math.floor(h * scale + 0.5))
    if dw == w and dh == h then
        return pb
    end
    return pb:scale_simple(dw, dh, GdkPixbuf.InterpType.BILINEAR) or pb
end

local function load_pixbuf_raw(path)
    if not is_file(path) then return nil end
    local ok, pb = pcall(GdkPixbuf.Pixbuf.new_from_file, path)
    if ok and pb then return pb end
    return nil
end

local function load_anim_meta(dir)
    local meta = { durations = {}, sheet_frames = {}, fps = nil }
    for st, dur in pairs(DEFAULT_DURATIONS) do
        meta.durations[st] = dur
    end
    if not dir or not json then return meta end

    local meta_path = dir .. "/anim.json"
    if not is_file(meta_path) then return meta end
    local f = io.open(meta_path, "r")
    if not f then return meta end
    local content = f:read("*a")
    f:close()
    local ok, d = pcall(json.decode, content or "")
    if not ok or type(d) ~= "table" then return meta end

    for _, st in ipairs(ALL_STATES) do
        local key_ms = st .. "_ms"
        local val_ms = tonumber(d[key_ms])
        if val_ms then
            meta.durations[st] = math.max(30, math.min(3000, math.floor(val_ms)))
        end
        local key_fr = st .. "_frames"
        local val_fr = tonumber(d[key_fr])
        if val_fr and val_fr > 1 then
            meta.sheet_frames[st] = math.max(2, math.min(MAX_FRAMES, math.floor(val_fr)))
        end
    end

    if tonumber(d.fps) then
        meta.fps = math.max(10, math.min(30, math.floor(tonumber(d.fps))))
    end
    return meta
end

local function try_load_numbered(dir, name, target_size)
    local patterns = {
        { fmt = "%s/%s_%d.png", start = 0 },
        { fmt = "%s/%s_%d.png", start = 1 },
        { fmt = "%s/%s/%d.png", start = 0 },
        { fmt = "%s/%s/%d.png", start = 1 },
    }
    for _, p in ipairs(patterns) do
        local frames = {}
        for i = 0, MAX_FRAMES - 1 do
            local path = string.format(p.fmt, dir, name, p.start + i)
            local raw = load_pixbuf_raw(path)
            if not raw then break end
            table.insert(frames, scale_pixbuf_aspect(raw, target_size))
        end
        if #frames > 0 then
            return frames
        end
    end
    return nil
end

local function try_load_spritesheet(dir, name, hint_frames, target_size)
    for _, suffix in ipairs({ "sheet", "strip" }) do
        local path = string.format("%s/%s_%s.png", dir, name, suffix)
        local raw = load_pixbuf_raw(path)
        if raw then
            local w = raw:get_width()
            local h = raw:get_height()
            local nframes = hint_frames
            if not nframes or nframes <= 1 then
                if w > h and h > 0 then
                    nframes = math.floor(w / h)
                else
                    nframes = 1
                end
            end
            nframes = math.max(1, math.min(MAX_FRAMES, nframes))
            local fw = math.floor(w / nframes)
            if fw < 1 then
                nframes = 1
                fw = w
            end
            local frames = {}
            for i = 0, nframes - 1 do
                local sx = i * fw
                local sw = (i == nframes - 1) and (w - sx) or fw
                local sub = raw:new_subpixbuf(sx, 0, sw, h)
                if sub then
                    table.insert(frames, scale_pixbuf_aspect(sub, target_size))
                end
            end
            if #frames > 0 then
                return frames
            end
        end
    end
    return nil
end

local function load_named_pixbuf(cand_dirs, name_list, target_size)
    for _, dir in ipairs(cand_dirs) do
        if is_dir(dir) then
            for _, nm in ipairs(name_list) do
                local p = string.format("%s/%s.png", dir, nm)
                local raw = load_pixbuf_raw(p)
                if raw then
                    return scale_pixbuf_aspect(raw, target_size)
                end
            end
        end
    end
    return nil
end

local function load_state_frames(cand_dirs, state_name, hint_frames, target_size)
    local names = STATE_FILENAMES[state_name] or { state_name }

    for _, dir in ipairs(cand_dirs) do
        if is_dir(dir) then
            for _, nm in ipairs(names) do
                local seq = try_load_numbered(dir, nm, target_size)
                if seq then return seq end
                seq = try_load_spritesheet(dir, nm, hint_frames, target_size)
                if seq then return seq end
                local single = load_pixbuf_raw(string.format("%s/%s.png", dir, nm))
                if single then
                    return { scale_pixbuf_aspect(single, target_size) }
                end
            end
        end
    end

    -- Fallback inteligente hacia sprites base de assets/sprites/
    local fb_map = {
        music         = "music",
        video         = "hover",
        idle_static   = "idle",
        collab_laptop = "idle",
        collab_phone  = "hover",
        collab_book   = "thinking",
        music_coding  = "music",
        coding        = "thinking",
        dragged       = "error",
        falling       = "error",
        walking       = "idle",
    }
    local fb_name = fb_map[state_name] or state_name
    local fallback = utils.load_sprite(fb_name, target_size) or utils.load_sprite("idle", target_size)
    if fallback then
        return { scale_pixbuf_aspect(fallback, target_size) }
    end
    return {}
end

function png_animator.get_target_size()
    local sz = math.floor(tonumber(config.assistant_size) or 76)
    return math.max(64, math.min(140, sz))
end

function png_animator.get_window_size()
    local sz = png_animator.get_target_size()
    return sz + 4, sz + 8
end

function png_animator.get_active_dir()
    return active_dir
end

function png_animator.reload(target_size)
    current_size = target_size or png_animator.get_target_size()
    seqs = {}
    blinks = {}
    talkings = {}

    local cand_dirs = get_candidate_dirs()
    active_dir = cand_dirs[#cand_dirs]
    for _, d in ipairs(cand_dirs) do
        if is_dir(d) then
            active_dir = d
            break
        end
    end

    local meta = load_anim_meta(active_dir)

    for _, st in ipairs(ALL_STATES) do
        local frames = load_state_frames(cand_dirs, st, meta.sheet_frames[st], current_size)
        seqs[st] = {
            frames = frames,
            duration_ms = meta.durations[st] or DEFAULT_DURATIONS[st] or 300,
        }

        -- Carga de parpadeo específico de este estado
        local b_names = BLINK_FILENAMES[st] or { st .. "_blink", "blink" }
        local b_pb = load_named_pixbuf(cand_dirs, b_names, current_size)
        if b_pb then
            blinks[st] = b_pb
        end

        -- Carga de pose de habla específica de este estado
        local t_names = TALKING_FILENAMES[st] or { st .. "_talking", "talking" }
        local t_pb = load_named_pixbuf(cand_dirs, t_names, current_size)
        if t_pb then
            talkings[st] = t_pb
        end
    end

    -- Si no hay blink específico, reusar el general si existe
    local global_blink = load_named_pixbuf(cand_dirs, { "blink", "idle_blink", "4_1_static_blink" }, current_size)
    if global_blink then
        blinks["_global"] = global_blink
    end

    collectgarbage("step", 60)
end

local function ensure_loaded()
    local sz = png_animator.get_target_size()
    if not seqs.idle_static or current_size ~= sz then
        png_animator.reload(sz)
    end
end

-- Cálculo de deformaciones y poses físicas optimizadas para mínima latencia
local function compute_pose(state, is_talking, is_hovered, elapsed_ms)
    local eff = state or "idle_static"
    local t = (elapsed_ms or 0) * 0.001
    local ox, oy, sx, sy = 0, 0, 1.0, 1.0

    if eff == "dragged" then
        -- Colgando cómicamente suspendida por el cursor
        local swing = math.sin(t * 7.5) * 4.0
        ox = swing
        oy = -6.0
        sx = 0.94
        sy = 1.06
    elseif eff == "falling" then
        -- Caída con efecto de gravedad y estiramiento vertical
        local shake = math.sin(t * 22.0) * 1.5
        ox = shake
        oy = 2.0
        sx = 0.92
        sy = 1.08
    elseif eff == "walking" then
        -- Bamboleo rítmico tierno de caminata
        local step = math.sin(t * 11.0)
        ox = step * 1.8
        oy = -math.abs(step) * 3.5
        sx = 1.0 + step * 0.02
        sy = 1.0 - math.abs(step) * 0.03
    elseif eff == "music" or eff == "music_coding" then
        -- Ritmo de música (head bobbing enérgico pero suave)
        local b = math.abs(math.sin(t * 6.28318))
        oy = -4.5 * b
        sy = 1.0 + 0.038 * b - 0.015 * (1.0 - b)
        sx = 1.0 - 0.018 * b + 0.012 * (1.0 - b)
        ox = 2.2 * math.sin(t * 3.14159)
    elseif eff == "video" or eff == "collab_laptop" then
        -- Sentada / atenta a la pantalla: respiración muy sutil
        local s = 0.5 - 0.5 * math.cos(t * 1.5)
        sy = 1.0 + 0.012 * s
        sx = 1.0 - 0.006 * s
        oy = -1.2 * s
    elseif eff == "coding" then
        -- Escribiendo rápido en teclado (micro oscilación de brazos/cuerpo)
        local tap = math.sin(t * 14.0) * 0.8
        ox = tap
        oy = -1.5
        sy = 1.01
    elseif eff == "collab_phone" then
        -- Viendo el celular con inclinación ligera
        local s = 0.5 - 0.5 * math.cos(t * 2.0)
        oy = -1.5 * s
        ox = 0.8 * math.sin(t * 1.2)
    elseif eff == "collab_book" then
        -- Leyendo libro con calma
        local s = 0.5 - 0.5 * math.cos(t * 1.2)
        oy = -1.0 * s
        sy = 1.0 + 0.008 * s
    elseif eff == "thinking" then
        oy = -3.0 - 2.0 * math.sin(t * 2.8)
        ox = 1.8 * math.cos(t * 1.4)
        sy = 1.0 + 0.012 * math.cos(t * 2.8)
    elseif is_hovered then
        local s = 0.5 - 0.5 * math.cos(t * 2.4)
        oy = -3.0 - 1.2 * s
        sx = 1.02
        sy = 1.02 + 0.01 * s
    else
        -- Estático / Disociando: respiración relajada
        local s = 0.5 - 0.5 * math.cos(t * 1.8)
        sy = 1.0 + 0.016 * s
        sx = 1.0 - 0.008 * s
        oy = -1.6 * s
    end

    -- Modulación adicional al hablar
    if is_talking then
        local talk_mod = 0.5 + 0.5 * math.sin(t * 16.0)
        oy = oy - 2.5 * talk_mod
        sy = sy + 0.025 * talk_mod
        sx = sx - 0.012 * talk_mod
    end

    return eff, ox, oy, sx, sy
end

function png_animator.draw(cr, win_w, win_h, state, is_talking, is_hovered, elapsed_ms)
    ensure_loaded()

    local eff, ox, oy, sx, sy = compute_pose(state, is_talking, is_hovered, elapsed_ms or 0)
    local seq = seqs[eff] or seqs.idle_static or seqs.idle

    local pb = nil
    if seq and seq.frames and #seq.frames > 0 then
        local dur = math.max(30, seq.duration_ms or 200)
        local idx = (math.floor((elapsed_ms or 0) / dur) % #seq.frames) + 1
        pb = seq.frames[idx]
    end

    -- 1. Modulación de habla: si el modelo está hablando y hay sprite dedicado de boca abierta
    if is_talking then
        local t_pb = talkings[eff] or talkings.chatting
        if t_pb then
            -- Alterna entre boca abierta y neutra al hablar
            local talk_cycle = ((elapsed_ms or 0) % 220) < 110
            if talk_cycle then
                pb = t_pb
            end
        end
    end

    -- 2. Parpadeo orgánico natural cada 3.2 a 4.1 segundos (duración 120ms)
    local blink_target = blinks[eff] or blinks.idle_static or blinks._global
    if blink_target and not is_talking and eff ~= "dragged" and eff ~= "falling" then
        local cycle = 3600 -- 3.6s promedio
        local phase = (elapsed_ms or 0) % cycle
        if phase >= 3400 and phase <= 3520 then
            pb = blink_target
        end
    end

    local base_cx = win_w * 0.5
    local base_bottom = win_h - 6

    -- Sombra de contacto en el suelo (ajustada a la altura de salto/flotación)
    local shadow_rx = math.max(16, (pb and pb:get_width() or current_size) * 0.28)
    local lift = math.max(0.2, math.min(1.0, 1.0 + oy * 0.04))
    if eff ~= "falling" then
        cr:save()
        cr:translate(base_cx + ox * 0.4, base_bottom + 2)
        cr:scale(shadow_rx * lift, 5.0 * lift)
        local sh_pat = cairo.Pattern.create_radial(0, 0, 0.1, 0, 0, 1.0)
        sh_pat:add_color_stop_rgba(0, 0.03, 0.04, 0.08, 0.35 * lift)
        sh_pat:add_color_stop_rgba(1, 0.03, 0.04, 0.08, 0.0)
        cr:set_source(sh_pat)
        cr:arc(0, 0, 1.0, 0, 2 * math.pi)
        cr:fill()
        cr:restore()
    end

    -- Renderizado del personaje con transformación afín
    if pb then
        local pw = pb:get_width()
        local ph = pb:get_height()
        cr:save()
        cr:translate(base_cx + ox, base_bottom + oy)
        cr:scale(sx, sy)
        Gdk.cairo_set_source_pixbuf(cr, pb, -pw * 0.5, -ph)
        cr:paint()
        cr:restore()
    end

    -- Indicador discreto de pensamiento (3 puntos sutiles)
    if state == "thinking" then
        local t = (elapsed_ms or 0) * 0.006
        for i = 0, 2 do
            local dot_y = 12 + math.sin(t + i * 1.05) * 3
            cr:arc(base_cx - 8 + i * 8, dot_y, 2.2, 0, 2 * math.pi)
            cr:set_source_rgba(0.96, 0.68, 0.22, 0.88)
            cr:fill()
        end
    end
end

return png_animator

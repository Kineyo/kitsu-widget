----------------------------------------------------------------------
-- widget.lua  –  Main Floating Bubble with State Machine Sprites,
--                Real-Time Docked Panel Tracking (Player, Chat, Lyrics,
--                Bubbles), and RAM Controller (KITSU_RAM_BUDGET_MB).
--                Zero emojis anywhere.
----------------------------------------------------------------------
local lgi    = require("lgi")
local Gtk    = lgi.require("Gtk", "3.0")
local Gdk    = lgi.require("Gdk", "3.0")
local GLib   = lgi.GLib
local cairo  = lgi.cairo

local config        = require("config")
local utils         = require("utils")
local icons         = require("icons")
local animator      = require("animator")
local png_animator  = require("png_animator")
local wayland_layer = require("wayland_layer")
local fetchers      = require("fetchers")
local dbus_l        = require("dbus_listener")
local chat          = require("chat")
local bubbles       = require("bubbles")
local launcher      = require("launcher")
local mpris         = require("mpris")
local player        = require("player")
local lyrics        = require("lyrics")
local lyrics_bubble = require("lyrics_bubble")
local text_popup    = require("text_popup")
local model_mgr     = require("model_manager")

local ok_native, qwen_native = pcall(require, "qwen_native")
if not ok_native then qwen_native = nil end

local widget = {}
widget.window = nil
widget.state  = "idle" -- "idle" | "hover" | "chatting" | "music" | "grammar" | "error"

local sprites          = {}
local wx, wy           = 0, 0
local dragging         = false
local is_hovered       = false
local drag_ox          = 0
local drag_oy          = 0
local was_drag         = false
local active_snap_anim = nil
local snap_edge        = "right"
local active_override_state = nil
local assistant_anim_timer  = nil
local assistant_start_ms    = 0

-- Variables del sistema de estados y física (arrastre, caída, caminata, collab y habla)
local is_talking_state = false
local idle_collab_state = "idle_static"
local idle_collab_counter = 0
local idle_timer_id = nil
local is_falling = false
local is_walking = false
local is_dragged = false
local press_start_ms = 0
local last_active_action_ms = 0

local function get_widget_dims()
    if config.display_mode == "assistant" then
        return png_animator.get_window_size()
    end
    local s = config.BUBBLE_SIZE or 72
    return s, s
end

local function is_shift_held(event)
    if not event or event.state == nil then return false end
    if type(event.state) == "table" then
        return event.state.SHIFT_MASK == true
    elseif type(event.state) == "number" and Gdk.ModifierType and Gdk.ModifierType.SHIFT_MASK then
        return (event.state & Gdk.ModifierType.SHIFT_MASK) ~= 0
    end
    return false
end

local function stop_snap_anim()
    if active_snap_anim then
        active_snap_anim:stop()
        active_snap_anim = nil
    end
end

local function stop_assistant_anim()
    if assistant_anim_timer then
        pcall(function() GLib.source_remove(assistant_anim_timer) end)
        assistant_anim_timer = nil
    end
end

local function start_assistant_anim()
    stop_assistant_anim()
    if config.display_mode ~= "assistant" then return end
    if assistant_start_ms == 0 then
        assistant_start_ms = math.floor(GLib.get_monotonic_time() / 1000)
    end
    local fps = math.max(10, math.min(30, tonumber(config.assistant_fps) or 24))
    local interval = math.max(33, math.floor(1000 / fps))
    assistant_anim_timer = GLib.timeout_add(GLib.PRIORITY_DEFAULT, interval, function()
        if config.display_mode ~= "assistant" then
            assistant_anim_timer = nil
            return false
        end
        if widget.window and widget.window:get_visible() then
            widget.window:queue_draw()
        end
        return true
    end)
end

local function screen_size()
    return utils.screen_size()
end

-- Preload / resolve sprite for current state
local function get_current_sprite()
    local st = widget.state or "idle"
    local s = config.BUBBLE_SIZE or 72
    if not sprites[st] then
        sprites[st] = utils.load_sprite(st, s)
    end
    return sprites[st] or sprites["idle"]
end

local function refresh_effective_state()
    if is_dragged then
        widget.state = "dragged"
    elseif is_falling then
        widget.state = "falling"
    elseif is_walking then
        widget.state = "walking"
    elseif active_override_state and active_override_state ~= "idle" then
        widget.state = active_override_state
    elseif is_hovered then
        widget.state = "hover"
    elseif chat.visible or is_talking_state then
        widget.state = "chatting"
    else
        -- Detección contextual inteligente de estados de usuario
        local is_playing = (mpris.track and mpris.track.status == "Playing")
        local mpris_player = (mpris.track and (mpris.track.player or mpris.track.source or "") or ""):lower()
        local is_video_mpris = mpris_player:find("mpv", 1, true)
            or mpris_player:find("vlc", 1, true)
            or mpris_player:find("celluloid", 1, true)
            or mpris_player:find("totem", 1, true)
        local is_ide = utils.is_process_running and (
            utils.is_process_running("code")
            or utils.is_process_running("codium")
            or utils.is_process_running("vscodium")
            or utils.is_process_running("nvim")
        )
        local is_video = utils.is_process_running and (
            utils.is_process_running("mpv")
            or utils.is_process_running("vlc")
            or utils.is_process_running("celluloid")
        )
        local is_music_playing = is_playing and not is_video_mpris

        if is_music_playing and is_ide then
            widget.state = "music_coding"
        elseif is_video or (is_playing and is_video_mpris) then
            widget.state = "video"
        elseif is_music_playing then
            widget.state = "music"
        elseif is_ide then
            widget.state = "coding"
        else
            widget.state = idle_collab_state or "idle_static"
        end
    end
    if widget.window then
        widget.window:queue_draw()
    end
end

function widget.reload_avatar()
    sprites = {}
    utils.clear_cache()
    png_animator.reload()
    if widget.window then
        widget.window:queue_draw()
    end
end

function widget.reload_assistant()
    png_animator.reload()
    if config.display_mode == "assistant" and widget.window then
        local nw, nh = get_widget_dims()
        wx, wy = utils.clamp_to_screen(wx, wy, nw, nh, config.BUBBLE_MARGIN or 8)
        wayland_layer.resize(widget.window, nw, nh)
        wayland_layer.move(widget.window, wx, wy)
        widget.window:queue_draw()
    end
end

function widget.set_state(new_state)
    if new_state == "idle" then
        active_override_state = nil
    else
        active_override_state = new_state
    end
    refresh_effective_state()
end

-- Update all docked windows dynamically in real time when bubble moves
local function reposition_all_docked(edge_hint)
    local bw, bh = get_widget_dims()
    local bsize = math.max(bw, bh)
    local edge = edge_hint or snap_edge
    lyrics_bubble.reposition(wx, wy, bsize, edge)
    player.reposition(wx, wy, bsize, edge)
    chat.reposition(wx, wy, bsize, edge)
    bubbles.reposition(wx, wy, bsize)
    if launcher.reposition then
        launcher.reposition()
    end
end

local function animate_fall_and_walk(win, from_x, from_y)
    stop_snap_anim()
    local sw, sh = screen_size()
    local bw, bh = get_widget_dims()
    local m = config.BUBBLE_MARGIN or 8
    local floor_y = sh - bh - m - 40 -- Suelo encima de la barra de tareas

    -- Fase 1: Caída física libre si fue soltada en el aire
    if from_y < floor_y - 20 then
        is_falling = true
        is_walking = false
        refresh_effective_state()

        local start_y = from_y
        local fall_anim
        fall_anim = animator.new({
            duration = 680,
            ease = function(t) return t * t end, -- Aceleración cuadrática de gravedad
            on_update = function(t)
                local cy = utils.lerp(start_y, floor_y, t)
                wy = math.floor(cy)
                wayland_layer.move(win, wx, wy)
                reposition_all_docked("bottom")
            end,
            on_complete = function()
                is_falling = false
                wy = floor_y
                -- Fase 2: Caminata pausada hacia la esquina más cercana
                local target_x = (wx < (sw / 2)) and m or (sw - bw - m)
                snap_edge = (wx < (sw / 2)) and "left" or "right"
                local start_x = wx
                local dist = math.abs(target_x - start_x)
                if dist <= 2 then
                    wx = target_x
                    is_walking = false
                    wayland_layer.move(win, wx, wy)
                    reposition_all_docked(snap_edge)
                    refresh_effective_state()
                    if active_snap_anim == fall_anim then active_snap_anim = nil end
                    return
                end
                is_walking = true
                refresh_effective_state()

                local walk_duration = math.max(1000, math.min(5500, math.floor(dist * 10.0)))

                local walk_anim
                walk_anim = animator.new({
                    duration = walk_duration,
                    ease = utils.linear or function(t) return t end,
                    on_update = function(t)
                        local cx = utils.lerp(start_x, target_x, t)
                        wx = math.floor(cx)
                        wayland_layer.move(win, wx, wy)
                        reposition_all_docked(snap_edge)
                    end,
                    on_complete = function()
                        is_walking = false
                        wx = target_x
                        refresh_effective_state()
                        if active_snap_anim == walk_anim then
                            active_snap_anim = nil
                        end
                    end,
                })
                active_snap_anim = walk_anim
                walk_anim:start()
            end,
        })
        active_snap_anim = fall_anim
        fall_anim:start()
    else
        -- Ya está cerca del borde/suelo: caminata directa pausada
        local target_x = (from_x < (sw / 2)) and m or (sw - bw - m)
        snap_edge = (from_x < (sw / 2)) and "left" or "right"
        local start_x = from_x
        local dist = math.abs(target_x - start_x)
        if dist <= 2 then
            wx = target_x
            is_walking = false
            wayland_layer.move(win, wx, wy)
            reposition_all_docked(snap_edge)
            refresh_effective_state()
            return
        end
        is_walking = true
        refresh_effective_state()

        local walk_duration = math.max(1000, math.min(5500, math.floor(dist * 10.0)))

        local walk_anim
        walk_anim = animator.new({
            duration = walk_duration,
            ease = utils.linear or function(t) return t end,
            on_update = function(t)
                local cx = utils.lerp(start_x, target_x, t)
                wx = math.floor(cx)
                wayland_layer.move(win, wx, wy)
                reposition_all_docked(snap_edge)
            end,
            on_complete = function()
                is_walking = false
                wx = target_x
                refresh_effective_state()
                if active_snap_anim == walk_anim then
                    active_snap_anim = nil
                end
            end,
        })
        active_snap_anim = walk_anim
        walk_anim:start()
    end
end

local function snap_to_edge(win, from_x, from_y)
    if config.display_mode == "assistant" then
        animate_fall_and_walk(win, from_x, from_y)
        return
    end

    stop_snap_anim()
    local sw, sh = screen_size()
    local bw, bh = get_widget_dims()
    local m = config.BUBBLE_MARGIN or 8

    local d_left   = from_x
    local d_right  = sw - (from_x + bw)
    local d_top    = from_y
    local d_bottom = sh - (from_y + bh)

    local min_d = math.min(d_left, d_right, d_top, d_bottom)
    local tx, ty = from_x, from_y

    if min_d == d_left then
        tx = m
        snap_edge = "left"
    elseif min_d == d_right then
        tx = sw - bw - m
        snap_edge = "right"
    elseif min_d == d_top then
        ty = m
        snap_edge = "top"
    else
        ty = sh - bh - m - 48
        snap_edge = "bottom"
    end

    tx, ty = utils.clamp_to_screen(tx, ty, bw, bh, m)

    local start_x, start_y = from_x, from_y
    local anim
    anim = animator.new({
        duration = config.SNAP_DURATION_MS or 220,
        ease = utils.ease_out,
        on_update = function(t)
            local cx = utils.lerp(start_x, tx, t)
            local cy = utils.lerp(start_y, ty, t)
            wx, wy = math.floor(cx), math.floor(cy)
            wayland_layer.move(win, wx, wy)
            reposition_all_docked(snap_edge)
        end,
        on_complete = function()
            if active_snap_anim == anim then
                active_snap_anim = nil
            end
        end,
    })
    active_snap_anim = anim
    anim.value = 0
    anim.forward = true
    anim:start()
end

local function show_next_data()
    if config.skills and config.skills.data_bubbles == false then
        return true
    end
    local bw, bh = get_widget_dims()
    local text = fetchers.get_random_fact()
    if text and #text > 0 then
        bubbles.show(text, wx, wy, math.max(bw, bh), snap_edge)
    end
    return true
end

function widget.set_mode(mode_name, persist)
    stop_snap_anim()
    local target = (mode_name == "assistant") and "assistant" or "widget"
    local old_w, old_h = get_widget_dims()
    config.display_mode = target

    if target == "assistant" then
        png_animator.reload()
        start_assistant_anim()
    else
        stop_assistant_anim()
    end

    if widget.window then
        local nw, nh = get_widget_dims()
        local sw, sh = screen_size()
        local m = config.BUBBLE_MARGIN or 8
        if snap_edge == "right" then
            wx = sw - nw - m
        elseif snap_edge == "bottom" then
            wy = sh - nh - m - 48
        else
            wx = wx + math.floor((old_w - nw) * 0.5)
            wy = wy + math.floor((old_h - nh) * 0.5)
        end
        wx, wy = utils.clamp_to_screen(wx, wy, nw, nh, m)
        wayland_layer.resize(widget.window, nw, nh)
        wayland_layer.move(widget.window, wx, wy)
        widget.window:queue_draw()
        reposition_all_docked(snap_edge)
    end

    if persist ~= false then
        config.save()
    end
    if chat.update_mode_ui then
        pcall(chat.update_mode_ui)
    end

    local nw, nh = get_widget_dims()
    local msg = (target == "assistant")
        and "[Modo Asistente PNG] Animaciones activadas (Shift + Clic der. para volver)"
        or  "[Modo Widget Compacto] Burbuja de 72px activada (Shift + Clic der. para cambiar)"
    bubbles.show(msg, wx, wy, math.max(nw, nh), snap_edge, 3500)
end

function widget.toggle_mode()
    local next_mode = (config.display_mode == "assistant") and "widget" or "assistant"
    widget.set_mode(next_mode, true)
    return next_mode
end

local function on_draw(self, cr)
    if config.display_mode == "assistant" then
        local ww = self:get_allocated_width()
        local wh = self:get_allocated_height()
        if ww < 16 or wh < 16 then
            ww, wh = get_widget_dims()
        end

        cr:set_operator(cairo.Operator.SOURCE)
        cr:set_source_rgba(0, 0, 0, 0)
        cr:paint()
        cr:set_operator(cairo.Operator.OVER)
        cr:set_source_rgba(0, 0, 0, 0.004)
        cr:rectangle(0, 0, ww, wh)
        cr:fill()

        local is_playing = (mpris.track.status == "Playing")
        local is_talking = is_talking_state or (widget.state == "chatting" and chat.visible)
        local now_ms = math.floor(GLib.get_monotonic_time() / 1000)
        local elapsed_ms = math.max(0, now_ms - assistant_start_ms)
        png_animator.draw(cr, ww, wh, widget.state or "idle_static", is_talking, is_hovered, elapsed_ms)

        if is_playing then
            local bx, by, br = 14, wh - 16, 9.5
            cr:save()
            cr:arc(bx, by, br, 0, 2 * math.pi)
            cr:set_source_rgba(0.06, 0.07, 0.12, 0.96)
            cr:fill_preserve()
            cr:set_source_rgba(config.ACCENT_PINK[1], config.ACCENT_PINK[2], config.ACCENT_PINK[3], 0.90)
            cr:set_line_width(1.2)
            cr:stroke()
            cr:translate(bx - 6, by - 6)
            icons.draw(cr, "music", 12, 12, { 1, 1, 1, 1 })
            cr:restore()
        end

        if dbus_l.has_badge then
            local nx, ny, nr = ww - 14, 14, 7.5
            cr:save()
            cr:arc(nx, ny, nr, 0, 2 * math.pi)
            cr:set_source_rgba(0.96, 0.62, 0.04, 0.96)
            cr:fill_preserve()
            cr:set_source_rgba(1.0, 1.0, 1.0, 0.90)
            cr:set_line_width(1.1)
            cr:stroke()
            cr:restore()
        end

        return true
    end

    local s = config.BUBBLE_SIZE or 72
    local r = s / 2

    cr:set_operator(cairo.Operator.SOURCE)
    cr:set_source_rgba(0, 0, 0, 0)
    cr:paint()
    cr:set_operator(cairo.Operator.OVER)
    cr:set_source_rgba(0, 0, 0, 0.004)
    cr:rectangle(0, 0, s, s)
    cr:fill()

    local is_playing = (mpris.track.status == "Playing")
    local st = widget.state or "idle"
    local is_round = (config.rounded_corners == true)
    local inner_r = r - (config.GLOW_WIDTH or 2)

    -- 1. Soft ambient drop shadow
    cr:save()
    for k = 3, 1, -1 do
        if is_round then
            cr:arc(r, r + 2 + k * 0.7, r - 3, 0, 2 * math.pi)
        else
            cr:rectangle(r - inner_r + 1, r - inner_r + 2 + k * 0.7, (inner_r - 1) * 2, (inner_r - 1) * 2)
        end
        cr:set_source_rgba(0, 0, 0, 0.05 * (4 - k))
        cr:fill()
    end
    cr:restore()

    -- 2. State-aware radial / outline glow
    if is_hovered or is_playing or st ~= "idle" then
        cr:save()
        local gc = config.ACCENT
        if st == "music" or is_playing then
            gc = config.ACCENT_PINK
        elseif st == "grammar" then
            gc = { 0.20, 0.83, 0.60 }
        elseif st == "error" then
            gc = { 0.94, 0.27, 0.27 }
        end

        if is_round then
            cr:arc(r, r, r, 0, 2 * math.pi)
            local glow = cairo.Pattern.create_radial(r, r, r - 6, r, r, r)
            glow:add_color_stop_rgba(0, gc[1], gc[2], gc[3], is_hovered and 0.48 or 0.32)
            glow:add_color_stop_rgba(1, gc[1], gc[2], gc[3], 0.0)
            cr:set_source(glow)
            cr:fill()
        else
            cr:rectangle(r - inner_r - 1.5, r - inner_r - 1.5, (inner_r + 1.5) * 2, (inner_r + 1.5) * 2)
            cr:set_source_rgba(gc[1], gc[2], gc[3], is_hovered and 0.75 or 0.40)
            cr:set_line_width(2.0)
            cr:stroke()
        end
        cr:restore()
    end

    -- 3. Dark background (Circle or Square)
    cr:save()
    if is_round then
        cr:arc(r, r, inner_r, 0, 2 * math.pi)
        utils.set_colour(cr, config.BG)
        cr:fill()
    else
        cr:rectangle(r - inner_r, r - inner_r, inner_r * 2, inner_r * 2)
        utils.set_colour(cr, config.BG)
        cr:fill_preserve()
        local acc = config.ACCENT or { 0.8, 0.8, 0.8 }
        cr:set_source_rgba(acc[1], acc[2], acc[3], 0.70)
        cr:set_line_width(1.4)
        cr:stroke()
    end
    cr:restore()

    -- 4. State sprite / avatar rendered inside mask
    local pb = get_current_sprite()
    if pb then
        utils.draw_avatar(cr, pb, r, r, inner_r - 0.5, is_round)
    else
        cr:save()
        if is_round then
            cr:arc(r, r, inner_r - 0.5, 0, 2 * math.pi)
        else
            cr:rectangle(r - inner_r + 0.5, r - inner_r + 0.5, (inner_r - 0.5) * 2, (inner_r - 0.5) * 2)
        end
        cr:set_source_rgba(config.ACCENT[1], config.ACCENT[2], config.ACCENT[3], 0.25)
        cr:fill()
        icons.draw(cr, "cpu", s, s, { 1, 1, 1, 0.9 })
        cr:restore()
    end

    -- 5. Vector Music badge (bottom-left) when playing
    if is_playing then
        local bx, by, br = 14, s - 14, 9.5
        cr:save()
        if is_round then
            cr:arc(bx, by, br, 0, 2 * math.pi)
        else
            cr:rectangle(bx - br, by - br, br * 2, br * 2)
        end
        cr:set_source_rgba(0.06, 0.07, 0.12, 0.96)
        cr:fill_preserve()
        cr:set_source_rgba(config.ACCENT_PINK[1], config.ACCENT_PINK[2], config.ACCENT_PINK[3], 0.90)
        cr:set_line_width(1.2)
        cr:stroke()
        cr:translate(bx - 6, by - 6)
        icons.draw(cr, "music", 12, 12, { 1, 1, 1, 1 })
        cr:restore()
    end

    -- 6. Vector Notification badge (top-right)
    if dbus_l.has_badge then
        local nx, ny, nr = s - 14, 14, 7.5
        cr:save()
        if is_round then
            cr:arc(nx, ny, nr, 0, 2 * math.pi)
        else
            cr:rectangle(nx - nr, ny - nr, nr * 2, nr * 2)
        end
        cr:set_source_rgba(0.96, 0.62, 0.04, 0.96)
        cr:fill_preserve()
        cr:set_source_rgba(1.0, 1.0, 1.0, 0.90)
        cr:set_line_width(1.1)
        cr:stroke()
        cr:restore()
    end

    return true
end

function widget.build()
    local bw, bh = get_widget_dims()

    local win = Gtk.Window {
        type = wayland_layer.window_type(),
        title = "Kitsu Desktop Widget",
        decorated = false,
        skip_taskbar_hint = true,
        skip_pager_hint = true,
        resizable = false,
        accept_focus = false,
        type_hint = Gdk.WindowTypeHint.DOCK,
        default_width  = bw,
        default_height = bh,
    }
    win:set_keep_above(true)
    win:set_accept_focus(false)
    pcall(function() win:set_focus_on_map(false) end)
    win:set_app_paintable(true)
    win:set_size_request(bw, bh)
    wayland_layer.register(win, {
        layer = "overlay",
        keyboard = "none",
        namespace = "kitsu-widget",
        w = bw,
        h = bh,
    })
    win:set_tooltip_text("Kitsu Desktop Companion\n- Clic izquierdo: Chat IA y Ajustes\n- Arrastrar: Mover widget\n- Clic derecho / Scroll: Datos en vivo\n- Shift + Clic derecho: Cambiar modo (Widget / Asistente PNG)\n- Clic central: Mini-Reproductor")

    local screen = win:get_screen()
    local visual = screen:get_rgba_visual()
    if visual then win:set_visual(visual) end

    -- Preload all state sprites from assets/sprites/ and assistant PNG sequences
    local s = config.BUBBLE_SIZE or 72
    for _, st in ipairs({ "idle", "hover", "chatting", "thinking", "music", "grammar", "error" }) do
        sprites[st] = utils.load_sprite(st, s)
    end
    if config.display_mode == "assistant" then
        png_animator.reload()
    end

    win:add_events(
        Gdk.EventMask.BUTTON_PRESS_MASK +
        Gdk.EventMask.BUTTON_RELEASE_MASK +
        Gdk.EventMask.POINTER_MOTION_MASK +
        Gdk.EventMask.ENTER_NOTIFY_MASK +
        Gdk.EventMask.LEAVE_NOTIFY_MASK +
        Gdk.EventMask.SCROLL_MASK)

    win.on_draw = on_draw

    win.on_grab_broken_event = function()
        if not wayland_layer.is_active() then
            pcall(function()
                local gwin = win:get_window()
                if gwin then
                    local seat = gwin:get_display():get_default_seat()
                    if seat then seat:ungrab() end
                end
            end)
        end
        dragging = false
        was_drag = false
        if is_dragged then
            is_dragged = false
            refresh_effective_state()
        end
        return false
    end

    win.on_enter_notify_event = function()
        if not dragging then
            is_hovered = true
            local gdk_win = win:get_window()
            if gdk_win then
                local display = gdk_win:get_display()
                local cursor = Gdk.Cursor.new_from_name(display, "pointer")
                gdk_win:set_cursor(cursor)
            end
            refresh_effective_state()
        end
        return false
    end

    win.on_leave_notify_event = function()
        is_hovered = false
        local gdk_win = win:get_window()
        if gdk_win then
            gdk_win:set_cursor(nil)
        end
        if dragging and wayland_layer.is_active() then
            local did_drag = was_drag
            dragging = false
            was_drag = false
            if is_dragged then
                is_dragged = false
            end
            if did_drag then
                snap_to_edge(win, wx, wy)
            end
        end
        refresh_effective_state()
        return false
    end

    win.on_scroll_event = function()
        lyrics_bubble.hide()
        show_next_data()
        return true
    end

    win.on_button_press_event = function(_, event)
        local cur_w, cur_h = get_widget_dims()
        local cur_sz = math.max(cur_w, cur_h)

        if event.button == 1 and (event.type == 5 or event.type == Gdk.EventType["2BUTTON_PRESS"]) then
            dragging = false
            was_drag = false
            is_dragged = false
            if config.display_mode == "assistant" then
                bubbles.hide()
                lyrics_bubble.hide()
                chat.build(win)
                chat.toggle(wx, wy, cur_sz, snap_edge)
                refresh_effective_state()
            else
                lyrics_bubble.hide()
                show_next_data()
            end
            return true
        end

        if event.button == 1 then
            stop_snap_anim()
            dragging = true
            was_drag = false
            drag_ox = event.x
            drag_oy = event.y
            press_start_ms = math.floor(GLib.get_monotonic_time() / 1000)
            if config.display_mode == "assistant" then
                is_dragged = true
                is_falling = false
                is_walking = false
                refresh_effective_state()
            end
            if not wayland_layer.is_active() then
                pcall(function()
                    local gwin = win:get_window()
                    if gwin then
                        local seat = gwin:get_display():get_default_seat()
                        if seat then seat:grab(gwin, Gdk.SeatCapabilities.POINTER, false, nil, nil, nil) end
                    end
                end)
            end
            return true
        elseif event.button == 2 then
            if not config.skills or config.skills.player ~= false then
                player.toggle(wx, wy, cur_sz, snap_edge)
            end
            return true
        elseif event.button == 3 then
            if is_shift_held(event) then
                widget.toggle_mode()
            else
                lyrics_bubble.hide()
                show_next_data()
            end
            return true
        end
        return true
    end

    -- Bounded-step drag synchronized with Wayland surface frame callback
    win.on_motion_notify_event = function(_, event)
        if not dragging then return false end
        local dx = event.x - drag_ox
        local dy = event.y - drag_oy
        if not was_drag and (math.abs(dx) > 5 or math.abs(dy) > 5) then
            was_drag = true
            if config.display_mode == "assistant" then
                is_dragged = true
                is_falling = false
                is_walking = false
                refresh_effective_state()
            end
        end
        if was_drag and not wayland_layer.is_move_pending(win) then
            local step_x = math.max(-64, math.min(64, math.floor(dx)))
            local step_y = math.max(-64, math.min(64, math.floor(dy)))
            if step_x ~= 0 or step_y ~= 0 then
                local cur_w, cur_h = get_widget_dims()
                local nx, ny = utils.clamp_to_screen(wx + step_x, wy + step_y, cur_w, cur_h, 4)
                if nx ~= wx or ny ~= wy then
                    wx, wy = nx, ny
                    wayland_layer.move_drag(win, wx, wy)
                    reposition_all_docked("auto")
                end
            end
        end
        return true
    end

    win.on_button_release_event = function(_, event)
        if event.button == 1 then
            if not wayland_layer.is_active() then
                pcall(function()
                    local gwin = win:get_window()
                    if gwin then
                        local seat = gwin:get_display():get_default_seat()
                        if seat then seat:ungrab() end
                    end
                end)
            end
            local did_drag = was_drag
            local held_ms = math.floor(GLib.get_monotonic_time() / 1000) - press_start_ms
            dragging = false
            was_drag = false
            if config.display_mode == "assistant" then
                if did_drag or held_ms >= 220 then
                    is_dragged = false
                    snap_to_edge(win, wx, wy)
                else
                    local collab_cycle = { "idle_static", "collab_phone", "collab_book", "collab_laptop" }
                    local next_idx = 1
                    for ci, st_name in ipairs(collab_cycle) do
                        if idle_collab_state == st_name then
                            next_idx = (ci % #collab_cycle) + 1
                            break
                        end
                    end
                    idle_collab_state = collab_cycle[next_idx]
                    GLib.timeout_add(GLib.PRIORITY_DEFAULT, 200, function()
                        if not dragging then
                            is_dragged = false
                            animate_fall_and_walk(win, wx, wy)
                        end
                        return false
                    end)
                end
                return true
            end

            if is_dragged then
                is_dragged = false
            end
            if did_drag then
                snap_to_edge(win, wx, wy)
            else
                local cur_w, cur_h = get_widget_dims()
                bubbles.hide()
                lyrics_bubble.hide()
                chat.build(win)
                chat.toggle(wx, wy, math.max(cur_w, cur_h), snap_edge)
                refresh_effective_state()
            end
            return true
        end
        return true
    end

    chat.on_invoke_bubble = function()
        show_next_data()
    end
    chat.on_state_change = function(st)
        if st == "chatting" or st == "streaming" then
            is_talking_state = true
        else
            is_talking_state = false
        end
        widget.set_state(st)
    end
    text_popup.on_state_change = function(st)
        widget.set_state(st)
    end
    bubbles.on_next = function()
        show_next_data()
    end

    launcher.get_orb = function()
        local cur_w, cur_h = get_widget_dims()
        return wx, wy, math.max(cur_w, cur_h)
    end
    launcher.is_blocked = function()
        return dragging
    end
    launcher.on_action = function(action_id)
        local cur_w, cur_h = get_widget_dims()
        local cur_sz = math.max(cur_w, cur_h)
        if action_id == "chat" then
            bubbles.hide()
            lyrics_bubble.hide()
            chat.build(win)
            chat.toggle(wx, wy, cur_sz, snap_edge)
        elseif action_id == "bubble" then
            lyrics_bubble.hide()
            show_next_data()
        elseif action_id == "music" then
            player.toggle(wx, wy, cur_sz, snap_edge)
        elseif action_id == "sys" then
            local ok_ag, openclaw = pcall(require, "openclaw_agent")
            if ok_ag and openclaw then
                openclaw.handle_slash_command("/sys", function(res)
                    GLib.idle_add(GLib.PRIORITY_DEFAULT, function()
                        bubbles.show("[Sistema] " .. (res or ""):gsub("\n+", " | "), wx, wy, cur_sz, snap_edge, 14000)
                        return false
                    end)
                end)
            else
                show_next_data()
            end
        elseif action_id == "shot" then
            local ok_ag, openclaw = pcall(require, "openclaw_agent")
            if ok_ag and openclaw then
                openclaw.handle_slash_command("/shot", function(res)
                    GLib.idle_add(GLib.PRIORITY_DEFAULT, function()
                        bubbles.show(res or "[Captura completada]", wx, wy, cur_sz, snap_edge, 8000)
                        return false
                    end)
                end)
            end
        elseif action_id == "quit" then
            Gtk.main_quit()
        end
    end

    fetchers.on_update = function()
        win:queue_draw()
    end

    mpris.on_status_change = function(status)
        refresh_effective_state()
        if config.LYRICS_ENABLED then
            lyrics.set_status(status)
        end
    end

    mpris.on_track_change = function(track)
        refresh_effective_state()
        if player.update_ui then player.update_ui() end
        local cur_w, cur_h = get_widget_dims()
        local cur_sz = math.max(cur_w, cur_h)
        if track and #track.title > 0 and track.status ~= "Stopped" then
            local src_tag = (track.source == "spotify") and "[Spotify]" or "[YT Music]"
            local song_text = src_tag .. " " .. track.title
            if track.artist and #track.artist > 0 and track.artist ~= "YouTube Music" then
                song_text = song_text .. " - " .. track.artist
            end
            bubbles.show(song_text, wx, wy, cur_sz, snap_edge, 12000)
        end
        if config.LYRICS_ENABLED then
            lyrics.set_track(track)
        end
    end

    lyrics.on_line_change = function(text)
        if config.LYRICS_ENABLED then
            local cur_w, cur_h = get_widget_dims()
            lyrics_bubble.show_line(text, wx, wy, math.max(cur_w, cur_h), snap_edge)
        end
    end

    lyrics.on_hide = function()
        lyrics_bubble.hide()
    end

    mpris.add_track_listener(function(track)
        if config.LYRICS_ENABLED then
            lyrics.set_track(track)
        end
    end)

    mpris.add_position_listener(function(pos, len)
        if config.LYRICS_ENABLED then
            lyrics.on_position(pos, len)
        end
    end)

    mpris.add_status_listener(function(status)
        refresh_effective_state()
        if config.LYRICS_ENABLED then
            lyrics.set_status(status)
        end
    end)

    dbus_l.on_notify = function()
        if dbus_l.notification then
            local notif = dbus_l.notification
            local text = "[Notificacion] " .. (notif.summary or "")
            if notif.body and #notif.body > 0 and notif.body ~= notif.summary then
                text = text .. "\n" .. notif.body
            end
            local cur_w, cur_h = get_widget_dims()
            bubbles.show(text, wx, wy, math.max(cur_w, cur_h), snap_edge)
        end
        win:queue_draw()
    end

    widget.window = win
    return win
end

function widget.start()
    local win = widget.window
    if not win then return end

    local sw, sh = screen_size()
    local bw, bh = get_widget_dims()
    wx = sw - bw - (config.BUBBLE_MARGIN or 8)
    wy = sh - bh - (config.BUBBLE_MARGIN or 8) - 60
    snap_edge = "right"

    wayland_layer.show(win, wx, wy, bw, bh)
    win:set_opacity(1)
    if config.display_mode == "assistant" then
        start_assistant_anim()
    end

    fetchers.start()
    dbus_l.start()
    mpris.start()

    -- Verify & auto-download default GGUF models (LFM3-1.7B-Q4_K_M) on first run
    GLib.timeout_add(GLib.PRIORITY_DEFAULT, 800, function()
        local st = model_mgr.status()
        if not st.grammar.ready or not st.chat.ready then
            local cw, ch = get_widget_dims()
            bubbles.show("[Instalacion IA] Descargando modelo local LiquidAI LFM3-1.7B...", wx, wy, math.max(cw, ch), snap_edge, 10000)
            model_mgr.ensure_defaults(nil, function(ok_all)
                if ok_all then
                    local cw2, ch2 = get_widget_dims()
                    bubbles.show("[Modelo Listo] LFM3-1.7B-Q4_K_M.gguf verificado.", wx, wy, math.max(cw2, ch2), snap_edge, 6000)
                end
            end)
        end
        return false
    end)

    if config.LYRICS_ENABLED then
        GLib.timeout_add(GLib.PRIORITY_DEFAULT, 500, function()
            if mpris.track and #mpris.track.title > 0 and mpris.track.status == "Playing" then
                lyrics.set_track(mpris.track)
            end
            return false
        end)
    end

    if not config.skills or config.skills.global_text_menu ~= false then
        text_popup.start_watcher()
    end

    -- RAM hygiene timer (Lua GC + C++ malloc_trim/mmap guard)
    GLib.timeout_add(GLib.PRIORITY_DEFAULT, 20000, function()
        collectgarbage("step", 120)
        if qwen_native and qwen_native.get_memory_stats then
            local ms = qwen_native.get_memory_stats()
            local rss_trim_mb = math.max(420, (tonumber(os.getenv("KITSU_RAM_BUDGET_MB")) or 1600) * 0.85)
            if ms and ms.total_rss_mb and ms.total_rss_mb > rss_trim_mb then
                pcall(qwen_native.trim_memory)
                collectgarbage("collect")
            end
        end
        return true
    end)

    -- Temporizador ocioso y rotación estocástica de actividades Collab (Teléfono, Libro, Laptop, Disociación)
    local last_poll_ide = nil
    local last_poll_video = nil
    GLib.timeout_add(GLib.PRIORITY_DEFAULT, 8000, function()
        if is_dragged or is_falling or is_walking then
            return true
        end

        local is_playing = (mpris.track and mpris.track.status == "Playing")
        local is_ide = utils.is_process_running and (
            utils.is_process_running("code")
            or utils.is_process_running("codium")
            or utils.is_process_running("vscodium")
            or utils.is_process_running("nvim")
        ) or false
        local is_video = utils.is_process_running and (
            utils.is_process_running("mpv")
            or utils.is_process_running("vlc")
            or utils.is_process_running("celluloid")
        ) or false

        if is_ide ~= last_poll_ide or is_video ~= last_poll_video then
            last_poll_ide = is_ide
            last_poll_video = is_video
            refresh_effective_state()
        end

        if not is_playing and not is_ide and not is_video and not is_hovered and not chat.visible and not is_talking_state then
            idle_collab_counter = idle_collab_counter + 1
            -- Cada ~16-24 segundos alterna aleatoriamente una actividad
            if idle_collab_counter >= 2 then
                idle_collab_counter = 0
                local r = math.random(1, 100)
                if r <= 45 then
                    idle_collab_state = "idle_static" -- Disociando / mirando al vacío
                elseif r <= 70 then
                    idle_collab_state = "collab_phone"  -- Usa el teléfono
                elseif r <= 88 then
                    idle_collab_state = "collab_book"   -- Lee un libro
                else
                    idle_collab_state = "collab_laptop" -- Atenta a la laptop
                end
                refresh_effective_state()
            end
        else
            idle_collab_counter = 0
        end
        return true
    end)

    GLib.timeout_add(GLib.PRIORITY_DEFAULT, 3000, function()
        show_next_data()
        return false
    end)
    GLib.timeout_add(GLib.PRIORITY_DEFAULT, config.DBUBBLE_CYCLE_MS, show_next_data)
end

return widget

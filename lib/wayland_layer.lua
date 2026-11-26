----------------------------------------------------------------------
-- wayland_layer.lua  –  Adaptador nativo zwlr_layer_shell_v1 para GTK3
--                       en Wayland (con fallback transparente a X11).
----------------------------------------------------------------------
local lgi = require("lgi")
local Gtk = lgi.require("Gtk", "3.0")
local Gdk = lgi.require("Gdk", "3.0")

local ok_ls, layer_shell = pcall(require, "kitsu_layer_shell")
if not ok_ls then layer_shell = nil end

local wayland_layer = {}
local entries = setmetatable({}, { __mode = "k" })
local active_cached = nil

local function get_display_ptr()
    local dpy = Gdk.Display.get_default()
    if not dpy then return nil end
    return dpy._native
end

function wayland_layer.is_active()
    if active_cached ~= nil then
        return active_cached
    end
    if not layer_shell or not layer_shell.is_available then
        active_cached = false
        return false
    end
    local dpy_ptr = get_display_ptr()
    if not dpy_ptr then
        active_cached = false
        return false
    end
    local ok, avail = pcall(layer_shell.is_available, dpy_ptr)
    active_cached = (ok and avail == true)
    return active_cached
end

function wayland_layer.window_type()
    if wayland_layer.is_active() then
        return Gtk.WindowType.TOPLEVEL
    end
    return Gtk.WindowType.POPUP
end

function wayland_layer.detach(win)
    local ent = entries[win]
    if not ent then return end
    if ent.handle and layer_shell and layer_shell.detach then
        pcall(layer_shell.detach, ent.handle)
    end
    ent.handle = nil
end

function wayland_layer.register(win, opts)
    if not win then return nil end
    opts = opts or {}
    local ent = entries[win] or {}
    ent.layer     = opts.layer or ent.layer or "overlay"
    ent.keyboard  = opts.keyboard or ent.keyboard or "none"
    ent.namespace = opts.namespace or ent.namespace or "kitsu-widget"
    ent.w         = opts.w or ent.w or 72
    ent.h         = opts.h or ent.h or 72
    ent.x         = opts.x or ent.x or 0
    ent.y         = opts.y or ent.y or 0
    entries[win] = ent

    if not ent.destroy_hooked then
        ent.destroy_hooked = true
        local prev_destroy = win.on_destroy
        win.on_destroy = function(self, ...)
            wayland_layer.detach(self)
            if type(prev_destroy) == "function" then
                return prev_destroy(self, ...)
            end
        end
    end
    return ent
end

local function ensure_attached(win, ent)
    if not wayland_layer.is_active() then return nil end
    if ent.handle then return ent.handle end

    local dpy_ptr = get_display_ptr()
    if not dpy_ptr then return nil end

    win:realize()
    local gdk_win = win:get_window()
    if not gdk_win or not gdk_win._native then return nil end

    local h, err = layer_shell.attach(
        dpy_ptr,
        gdk_win._native,
        math.max(1, math.floor(ent.w)),
        math.max(1, math.floor(ent.h)),
        math.floor(ent.x),
        math.floor(ent.y),
        ent.layer,
        ent.keyboard,
        ent.namespace
    )
    if h then
        ent.handle = h
    else
        io.stderr:write("[wayland_layer] WARN attach(" .. tostring(ent.namespace) .. "): " .. tostring(err) .. "\n")
    end
    return ent.handle
end

function wayland_layer.show(win, x, y, w, h)
    if not win then return end
    local ent = entries[win] or wayland_layer.register(win, {})
    if x ~= nil then ent.x = math.floor(x) end
    if y ~= nil then ent.y = math.floor(y) end
    if w ~= nil then ent.w = math.max(1, math.floor(w)) end
    if h ~= nil then ent.h = math.max(1, math.floor(h)) end

    win:set_size_request(ent.w, ent.h)
    win:resize(ent.w, ent.h)

    if wayland_layer.is_active() then
        local handle = ensure_attached(win, ent)
        if handle then
            layer_shell.resize(handle, ent.w, ent.h)
            layer_shell.move(handle, ent.x, ent.y)
        end
        if not win:get_visible() then
            win:show_all()
        end
    else
        win:move(ent.x, ent.y)
        if not win:get_visible() then
            win:show_all()
        end
    end
end

function wayland_layer.hide(win)
    if not win then return end
    if wayland_layer.is_active() then
        wayland_layer.detach(win)
    end
    win:hide()
end

function wayland_layer.move(win, x, y)
    if not win then return end
    local nx = math.floor(x or 0)
    local ny = math.floor(y or 0)
    local ent = entries[win]
    if ent then
        ent.x = nx
        ent.y = ny
    end
    if wayland_layer.is_active() and ent and ent.handle then
        layer_shell.move(ent.handle, nx, ny)
    else
        win:move(nx, ny)
    end
end

function wayland_layer.move_drag(win, x, y)
    if not win then return end
    local nx = math.floor(x or 0)
    local ny = math.floor(y or 0)
    local ent = entries[win]
    if ent then
        ent.x = nx
        ent.y = ny
    end
    if wayland_layer.is_active() and ent and ent.handle then
        layer_shell.move_drag(ent.handle, nx, ny)
    else
        win:move(nx, ny)
    end
end

function wayland_layer.is_move_pending(win)
    if not win or not wayland_layer.is_active() then return false end
    local ent = entries[win]
    if ent and ent.handle and layer_shell.is_move_pending then
        return layer_shell.is_move_pending(ent.handle) == true
    end
    return false
end

function wayland_layer.resize(win, w, h)
    if not win then return end
    local nw = math.max(1, math.floor(w or 72))
    local nh = math.max(1, math.floor(h or 72))
    local ent = entries[win]
    if ent then
        ent.w = nw
        ent.h = nh
    end
    win:set_size_request(nw, nh)
    win:resize(nw, nh)
    if wayland_layer.is_active() and ent and ent.handle then
        layer_shell.resize(ent.handle, nw, nh)
    end
end

return wayland_layer

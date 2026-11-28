-- ============================================================================
-- lua/brain.lua  -  Cerebro reactivo de Kitsu (C11 + Wayland + Liquid AI)
-- Recargable en caliente con SIGHUP.
-- ============================================================================

local function env_num(name, default_val)
    local v = os.getenv(name)
    if v and #v > 0 then
        local n = tonumber(v)
        if n and n >= 0 then return n end
    end
    return default_val
end

local DEBOUNCE_MUSIC_MS  = env_num("KITSU_DEBOUNCE_MUSIC_SEC", 12) * 1000
local DEBOUNCE_WINDOW_MS = env_num("KITSU_DEBOUNCE_WINDOW_SEC", 20) * 1000
local COOLDOWN_MS        = env_num("KITSU_COOLDOWN_SEC", 180) * 1000
local BUBBLE_SEC         = env_num("KITSU_BUBBLE_SEC", 7)
local MEMORY_CAP         = 20

local SYSTEM_PROMPT =
    "Eres Kitsu, un companero de escritorio amigable y casual. " ..
    "Responde con UNA sola frase corta en espanol natural (maximo 18 palabras), " ..
    "sin emojis, sin comillas y sin explicar instrucciones."

local state = {
    music_playing      = false,
    window_kind        = nil,
    idle_collab_state  = "idle",
    last_collab_ms     = 0,
    ai_busy            = false,
    talking_until      = 0,
    bubble_visible     = false,
    last_comment_ms    = 0,
    active_job_id      = 0,
    manual_click_job   = 0,
    pending            = nil,   -- { kind, title, subtitle, url, due_ms, key }
    current            = nil,   -- ultima actividad conocida
    memory_ring        = {},    -- buffer circular de los ultimos 20 titulos
    memory_idx         = 0,
}

local COLLAB_CYCLE = { "idle", "collab_phone", "collab_book", "collab_laptop" }
local COLLAB_IDX   = 1

local function trim(s)
    if not s then return "" end
    return (s:gsub("^%s+", ""):gsub("%s+$", ""))
end

local function normalize_key(kind, title, subtitle)
    local t = trim(title):lower():gsub("%s+", " ")
    local s = trim(subtitle):lower():gsub("%s+", " ")
    return (kind or "web") .. "|" .. t .. "|" .. s
end

local function already_commented(key)
    for i = 1, #state.memory_ring do
        if state.memory_ring[i] == key then
            return true
        end
    end
    return false
end

local function remember_key(key)
    state.memory_idx = (state.memory_idx % MEMORY_CAP) + 1
    state.memory_ring[state.memory_idx] = key
end

local function base_sprite_state()
    if state.music_playing and state.window_kind == "code" then
        return "music_coding"
    elseif state.music_playing then
        return "music"
    elseif state.window_kind == "video" then
        return "video"
    elseif state.window_kind == "code" then
        return "coding"
    elseif state.window_kind == "colab" then
        return "collab_laptop"
    end
    return state.idle_collab_state or "idle"
end

local function refresh_sprite(now)
    local _ = now
    widget.set_state(base_sprite_state())
end

local function classify_window(title, app_id)
    local lt = (title or ""):lower()
    local la = (app_id or ""):lower()

    if lt:find("colab") or lt:find("colaboratory") or lt:find("jupyter") then
        return "colab", "Google Colab"
    end
    if la:find("mpv") or la:find("vlc") or la:find("celluloid") or la:find("totem") or
       lt:find("netflix") or lt:find("disney") or lt:find("prime video") or lt:find("hbo") or
       lt:find("max ") or lt:find("crunchyroll") or lt:find("animeflv") or lt:find("anilist") or
       lt:find("twitch") or (lt:find("youtube") and not lt:find("youtube music")) then
        return "video", "Video"
    end
    if la:find("code") or la:find("codium") or la:find("zed") or la:find("nvim") or la:find("neovim") or
       la:find("helix") or la:find("sublime") or la:find("cursor") or la:find("jetbrains") or
       lt:find("visual studio code") or lt:find("vscodium") or lt:find("%.c ") or lt:find("%.lua") or
       lt:find("%.py") or lt:find("%.rs") or lt:find("%.ts") or lt:find("%.js") then
        return "code", "Editor"
    end
    if la:find("firefox") or la:find("chrom") or la:find("brave") or la:find("vivaldi") or la:find("zen") then
        if lt:find("youtube music") or lt:find("spotify") then
            return "music", "Musica Web"
        end
        return "web", "Navegador"
    end
    return nil, nil
end

local function schedule_activity(kind, title, subtitle, url, debounce_ms)
    title = trim(title)
    subtitle = trim(subtitle)
    if #title < 2 then return end

    local key = normalize_key(kind, title, subtitle)
    local cand = {
        kind     = kind,
        title    = title,
        subtitle = subtitle,
        url      = trim(url),
        key      = key,
        due_ms   = widget.now_ms() + debounce_ms,
    }
    state.current = cand

    if already_commented(key) then
        return
    end
    state.pending = cand
end

local function dispatch_ai(cand, is_manual)
    local act_label = cand.kind
    if cand.kind == "music" then act_label = "Musica"
    elseif cand.kind == "video" or cand.kind == "series" or cand.kind == "anime" then act_label = "Video"
    elseif cand.kind == "colab" then act_label = "Colab"
    elseif cand.kind == "code" then act_label = "Codigo"
    else act_label = "Web" end

    local full_title = cand.title
    if #cand.subtitle > 0 then
        full_title = cand.subtitle .. " - " .. cand.title
    end

    local user_prompt = string.format(
        "[%s | %s | {{RAG}}]\nHaz un comentario breve, natural y casual sobre esto:",
        act_label, full_title
    )

    state.ai_busy = true
    state.talking_until = 0
    refresh_sprite(widget.now_ms())

    state.active_job_id = widget.request_ai({
        kind          = cand.kind,
        title         = cand.title,
        subtitle      = cand.subtitle,
        url           = cand.url,
        system_prompt = SYSTEM_PROMPT,
        user_prompt   = user_prompt,
    })
    if is_manual then
        state.manual_click_job = state.active_job_id
    end
    remember_key(cand.key)
end

function on_init()
    local mode = widget.get_mode and widget.get_mode() or "assistant"
    local now = widget.now_ms()
    state.last_collab_ms = now
    widget.log(string.format(
        "brain.lua listo (modo=%s, debounce music=%dms, win=%dms, cooldown=%dms)",
        mode, DEBOUNCE_MUSIC_MS, DEBOUNCE_WINDOW_MS, COOLDOWN_MS
    ))
    state.talking_until = now + 3500
    state.bubble_visible = true
    refresh_sprite(now)
    widget.say("Kitsu en linea (" .. mode .. "). Clic izq: alzar | Clic der/central: modo", 3.5)
end

function on_mode_change(mode)
    local now = widget.now_ms()
    widget.log("Cambio de modo a: " .. tostring(mode))
    state.talking_until = now + 3000
    state.bubble_visible = true
    refresh_sprite(now)
    if mode == "assistant" then
        widget.say("Modo asistente PNG activado.", 3)
    else
        widget.say("Modo widget compacto activado.", 3)
    end
end

function on_mpris(ev)
    local playing = (ev.status == "Playing")
    state.music_playing = playing
    refresh_sprite(widget.now_ms())

    if playing and ev.title and #ev.title > 0 then
        local title = trim(ev.title)
        local artist = trim(ev.artist)
        if #artist == 0 and title:find(" %- ") then
            local a, t = title:match("^(.-) %- (.*)$")
            if a and t then artist = trim(a); title = trim(t) end
        end
        schedule_activity("music", title, artist, "", DEBOUNCE_MUSIC_MS)
    elseif not playing and state.pending and state.pending.kind == "music" then
        state.pending = nil
    end
end

function on_window(ev)
    local title = trim(ev.title)
    local app_id = trim(ev.app_id)
    if #title == 0 then return end

    -- Ignorar nuestra propia superficie por seguridad
    if app_id == "kitsu-widget" or title == "kitsu-widget" then return end

    local kind, label = classify_window(title, app_id)
    if kind == "code" or kind == "video" or kind == "colab" then
        state.window_kind = kind
    else
        state.window_kind = nil
    end
    refresh_sprite(widget.now_ms())

    if kind then
        schedule_activity(kind, title, label or app_id, "", DEBOUNCE_WINDOW_MS)
    end
end

function on_premid(ev)
    local act = trim(ev.activity):lower()
    if act == "" then act = "web" end
    if act == "music" then
        state.music_playing = true
        refresh_sprite(widget.now_ms())
        schedule_activity("music", ev.title, ev.subtitle, ev.url, DEBOUNCE_MUSIC_MS)
    else
        if act == "series" or act == "anime" or act == "video" then
            state.window_kind = "video"
        elseif act == "colab" then
            state.window_kind = "colab"
        elseif act == "code" then
            state.window_kind = "code"
        end
        refresh_sprite(widget.now_ms())
        schedule_activity(act, ev.title, ev.subtitle ~= "" and ev.subtitle or ev.app, ev.url, DEBOUNCE_WINDOW_MS)
    end
end

function on_tick(now)
    if state.talking_until > 0 and now >= state.talking_until then
        state.talking_until = 0
        state.bubble_visible = false
        refresh_sprite(now)
    end

    if not state.music_playing and not state.window_kind and (now - state.last_collab_ms) >= 18000 then
        state.last_collab_ms = now
        COLLAB_IDX = (COLLAB_IDX % #COLLAB_CYCLE) + 1
        state.idle_collab_state = COLLAB_CYCLE[COLLAB_IDX]
        refresh_sprite(now)
    end

    if state.pending and not state.ai_busy and now >= state.pending.due_ms then
        local since_last = now - state.last_comment_ms
        if state.last_comment_ms == 0 or since_last >= COOLDOWN_MS then
            local cand = state.pending
            state.pending = nil
            state.last_comment_ms = now
            dispatch_ai(cand, false)
        end
    end
end

function on_ai_result(res)
    if res.job_id ~= state.active_job_id then
        return
    end
    state.ai_busy = false
    local was_manual = (res.job_id == state.manual_click_job)
    if was_manual then
        state.manual_click_job = 0
    end
    local now = widget.now_ms()

    if res.ok and res.text and #res.text > 0 then
        state.talking_until = now + (BUBBLE_SEC * 1000)
        state.bubble_visible = true
        refresh_sprite(now)
        widget.say(res.text, BUBBLE_SEC)
        widget.log(string.format("Comentario (%dms, rag=%s): %s",
            res.latency_ms or 0, tostring(res.rag_used), res.text))
    elseif was_manual then
        local summary = "listo"
        if state.current and state.current.title and #state.current.title > 0 then
            summary = state.current.title
            if state.current.subtitle and #state.current.subtitle > 0 then
                summary = state.current.subtitle .. " - " .. summary
            end
        end
        state.talking_until = now + 5000
        state.bubble_visible = true
        refresh_sprite(now)
        widget.say("IA local offline | " .. summary, 5)
        widget.log("IA no disponible en clic manual (" .. tostring(res.error) .. ")")
    else
        widget.log("IA no disponible (" .. tostring(res.error) .. "), degradando silenciosamente.")
        state.bubble_visible = false
        widget.hide_bubble()
        refresh_sprite(now)
    end
end

function on_click(ev)
    local now = widget.now_ms()
    if ev.on_bubble then
        widget.hide_bubble()
        state.talking_until = 0
        state.bubble_visible = false
        refresh_sprite(now)
        return
    end

    if ev.button == 2 then
        if widget.toggle_mode then
            widget.toggle_mode()
        end
        return
    end

    if ev.button == 3 then
        if state.bubble_visible or state.talking_until > now then
            widget.hide_bubble()
            state.talking_until = 0
            state.bubble_visible = false
            refresh_sprite(now)
        elseif widget.toggle_mode then
            widget.toggle_mode()
        end
        return
    end

    if ev.button == 1 and not ev.pressed and not ev.was_drag then
        if not state.music_playing and not state.window_kind then
            COLLAB_IDX = (COLLAB_IDX % #COLLAB_CYCLE) + 1
            state.idle_collab_state = COLLAB_CYCLE[COLLAB_IDX]
            state.last_collab_ms = now
            refresh_sprite(now)
        end
        if state.current and not state.ai_busy then
            state.last_comment_ms = now
            dispatch_ai(state.current, true)
        end
    end
end

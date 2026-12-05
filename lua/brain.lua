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
local PREMID_TTL_MS      = 30000
local AI_WATCHDOG_MS     = 35000
local IDLE_REST_POSE_MS  = 60000
local MEMORY_CAP         = 20

local SYSTEM_PROMPT =
    "Eres Kitsu, un companero de escritorio amigable y casual. " ..
    "Responde con UNA sola frase corta en espanol natural (maximo 18 palabras), " ..
    "sin emojis, sin comillas y sin explicar instrucciones."

local state = {
    music_playing       = false,
    video_playing       = false,
    mpris_music_playing = false,
    mpris_video_playing = false,
    mpris_from_browser  = false,
    last_mpris          = nil,
    music_from_premid   = false,
    video_from_premid   = false,
    window_kind         = nil,   -- "code" | "video" | "colab" | "music" | nil
    window_from_premid  = false,
    active_is_browser   = false,
    premid_kind         = nil,
    premid_until_ms     = 0,
    idle_collab_state   = "idle",
    last_collab_ms      = 0,
    ai_busy             = false,
    ai_busy_since_ms    = 0,
    talking_until       = 0,
    bubble_visible      = false,
    last_comment_ms     = 0,
    active_job_id       = 0,
    manual_click_job    = 0,
    pending             = nil,   -- { kind, title, subtitle, url, due_ms, key }
    current             = nil,   -- ultima actividad conocida
    memory_ring         = {},    -- buffer circular de los ultimos 20 titulos
    memory_idx          = 0,
}

-- "collab_laptop" se reserva exclusivamente para Google Colab / notebooks.
local IDLE_REST_CYCLE = { "idle", "collab_phone", "idle", "collab_book" }
local IDLE_REST_IDX   = 1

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

local function is_browser_app_id(la)
    if not la or #la == 0 then return false end
    return la:find("firefox") ~= nil or
           la:find("chrom") ~= nil or
           la:find("brave") ~= nil or
           la:find("vivaldi") ~= nil or
           la == "zen" or la:find("zen[_%-]browser") ~= nil or la:find("%.zen$") ~= nil or
           la:find("microsoft%-edge") ~= nil or la == "edge" or
           la == "opera" or la:find("^opera") ~= nil or
           la:find("librewolf") ~= nil or
           la:find("floorp") ~= nil or
           la:find("waterfox") ~= nil or
           la:find("thorium") ~= nil or
           la:find("epiphany") ~= nil or
           la:find("falkon") ~= nil or
           la:find("qutebrowser") ~= nil
end

local function is_ide_app_id(la)
    if not la or #la == 0 then return false end
    return la == "code" or
           la:find("codium") ~= nil or
           la:find("vscode") ~= nil or
           la:find("code%-oss") ~= nil or
           la:find("code%-insiders") ~= nil or
           la:find("visualstudio%.code") ~= nil or
           la:find("nvim") ~= nil or
           la:find("neovim") ~= nil or
           la == "zed" or la:find("%.zed$") ~= nil or la:find("zed%-editor") ~= nil or
           la:find("jetbrains") ~= nil or
           la:find("pycharm") ~= nil or
           la:find("clion") ~= nil or
           la:find("goland") ~= nil or
           la:find("webstorm") ~= nil or
           la:find("intellij") ~= nil or
           la:find("android%-studio") ~= nil or
           la:find("sublime") ~= nil or
           la == "kate" or la:find("%.kate$") ~= nil or
           la:find("helix") ~= nil or
           la:find("emacs") ~= nil or
           la:find("cursor") ~= nil or
           la:find("windsurf") ~= nil or
           la:find("antigravity") ~= nil
end

local function is_video_player_id(s)
    if not s or #s == 0 then return false end
    return s:find("mpv") ~= nil or
           s:find("vlc") ~= nil or
           s:find("celluloid") ~= nil or
           s:find("totem") ~= nil or
           s:find("haruna") ~= nil or
           s:find("smplayer") ~= nil or
           s:find("kodi") ~= nil or
           s:find("freetube") ~= nil or
           s:find("clapper") ~= nil or
           s:find("stremio") ~= nil or
           s:find("showtime") ~= nil or
           s:find("dragon") ~= nil
end

local function is_music_player_id(s)
    if not s or #s == 0 then return false end
    return s:find("spotify") ~= nil or
           s:find("youtube%-music") ~= nil or
           s:find("youtube music") ~= nil or
           s:find("ytmusic") ~= nil or
           s:find("rhythmbox") ~= nil or
           s:find("audacious") ~= nil or
           s:find("elisa") ~= nil or
           s:find("lollypop") ~= nil or
           s:find("cmus") ~= nil or
           s:find("mpd") ~= nil or
           s:find("clementine") ~= nil or
           s:find("strawberry") ~= nil or
           s:find("amberol") ~= nil or
           s:find("gapless") ~= nil or
           s:find("tidal") ~= nil or
           s:find("cider") ~= nil or
           s:find("feishin") ~= nil or
           s:find("deadbeef") ~= nil or
           s:find("quodlibet") ~= nil or
           s:find("ncspot") ~= nil or
           s:find("supersonic") ~= nil
end

local function title_is_music_site(lt)
    if not lt or #lt == 0 then return false end
    return lt:find("youtube music") ~= nil or
           lt:find("spotify") ~= nil or
           lt:find("soundcloud") ~= nil or
           lt:find("bandcamp") ~= nil or
           lt:find("deezer") ~= nil or
           lt:find("apple music") ~= nil or
           lt:find("tidal") ~= nil or
           lt:find("qobuz") ~= nil
end

local function title_is_video_site(lt)
    if not lt or #lt == 0 then return false end
    if lt:find("youtube music") then return false end
    return lt:find("netflix") ~= nil or
           lt:find("disney") ~= nil or
           lt:find("prime video") ~= nil or
           lt:find("hbo max") ~= nil or
           lt:find("max %- ") ~= nil or
           lt:find("play%.max%.com") ~= nil or
           lt:find("crunchyroll") ~= nil or
           lt:find("animeflv") ~= nil or
           lt:find("anilist") ~= nil or
           lt:find("twitch") ~= nil or
           lt:find("vimeo") ~= nil or
           lt:find("kick") ~= nil or
           lt:find("rumble") ~= nil or
           lt:find("jellyfin") ~= nil or
           lt:find("plex") ~= nil or
           lt:find("bilibili") ~= nil or
           lt:find("dailymotion") ~= nil or
           lt:find("youtube") ~= nil
end

local function title_has_code_extension(lt)
    if not lt or #lt == 0 then return false end
    local exts = {
        "%.c", "%.h", "%.cpp", "%.hpp", "%.lua", "%.py",
        "%.rs", "%.ts", "%.tsx", "%.js", "%.jsx", "%.go",
        "%.java", "%.sh"
    }
    for i = 1, #exts do
        if lt:find(exts[i] .. "([^%w_])") or lt:find(exts[i] .. "$") then
            return true
        end
    end
    return false
end

local function recompute_media_flags()
    state.music_playing = state.mpris_music_playing or state.music_from_premid
    state.video_playing = state.mpris_video_playing or state.video_from_premid
end

local function reset_idle_pose(now)
    IDLE_REST_IDX = 1
    state.idle_collab_state = "idle"
    state.last_collab_ms = now
end

local function base_sprite_state()
    if state.window_kind == "code" and state.music_playing then
        return "music_coding"
    elseif state.window_kind == "code" then
        return "coding"
    elseif state.window_kind == "video" or state.video_playing then
        return "video"
    elseif state.window_kind == "colab" then
        return "collab_laptop"
    elseif state.music_playing then
        return "music"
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

    -- 1. Dedicated IDEs / code editors FIRST (prevents title keywords from misclassifying VSCodium)
    if is_ide_app_id(la) then
        return "code", "Editor"
    end

    -- 2. Dedicated video players SECOND
    if is_video_player_id(la) then
        return "video", "Video"
    end

    -- 3. Dedicated music players
    if is_music_player_id(la) then
        return "music", "Musica"
    end

    -- 4. Google Colab & notebooks
    if lt:find("colab") or lt:find("colaboratory") or lt:find("jupyter") or
       lt:find("%.ipynb") or lt:find("kaggle") or lt:find("deepnote") or lt:find("marimo") then
        return "colab", "Google Colab"
    end

    -- 5. Video websites in browser titles
    if title_is_video_site(lt) then
        return "video", "Video"
    end

    -- 6. Editor titles / code files in terminal emulators
    if lt:find("visual studio code") or lt:find("vscodium") or title_has_code_extension(lt) then
        return "code", "Editor"
    end

    -- 7. Browsers
    if is_browser_app_id(la) then
        if title_is_music_site(lt) then
            return "music", "Musica Web"
        end
        return "web", "Navegador"
    end

    return nil, nil
end

local function classify_browser_mpris(ev)
    local lt = trim(ev.title):lower()
    local lp = trim(ev.player):lower()
    local al = trim(ev.album)

    if state.window_kind == "video" or state.premid_kind == "video" or title_is_video_site(lt) then
        return "video"
    end
    if state.window_kind == "music" or state.premid_kind == "music" or
       title_is_music_site(lt) or title_is_music_site(lp) or #al > 0 then
        return "music"
    end
    -- Generic browser media playback without music indicators (e.g. embedded HTML5 video)
    return "video"
end

local function apply_mpris_state(ev)
    if not ev then
        state.mpris_music_playing = false
        state.mpris_video_playing = false
        state.mpris_from_browser = false
        recompute_media_flags()
        return nil
    end

    local playing = (ev.status == "Playing")
    local bn = trim(ev.bus_name):lower()
    local pl = trim(ev.player):lower()
    local combined = bn .. " " .. pl

    if not playing then
        state.mpris_music_playing = false
        state.mpris_video_playing = false
        state.mpris_from_browser = false
        recompute_media_flags()
        return nil
    end

    -- Check dedicated music apps before generic browser match (Electron music apps use chromium.* bus names)
    if is_music_player_id(combined) then
        state.mpris_music_playing = true
        state.mpris_video_playing = false
        state.mpris_from_browser = false
        recompute_media_flags()
        return "music"
    end

    if is_video_player_id(combined) then
        state.mpris_music_playing = false
        state.mpris_video_playing = true
        state.mpris_from_browser = false
        recompute_media_flags()
        return "video"
    end

    if is_browser_app_id(bn) or is_browser_app_id(pl) then
        state.mpris_from_browser = true
        local kind = classify_browser_mpris(ev)
        state.mpris_music_playing = (kind == "music")
        state.mpris_video_playing = (kind == "video")
        recompute_media_flags()
        return kind
    end

    -- Fallback for unknown dedicated audio players
    state.mpris_music_playing = true
    state.mpris_video_playing = false
    state.mpris_from_browser = false
    recompute_media_flags()
    return "music"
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
        state.pending = nil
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

    local now = widget.now_ms()
    local job_id = widget.request_ai({
        kind          = cand.kind,
        title         = cand.title,
        subtitle      = cand.subtitle,
        url           = cand.url,
        system_prompt = SYSTEM_PROMPT,
        user_prompt   = user_prompt,
    })

    if not job_id or job_id <= 0 then
        widget.log("request_ai no disponible (job_id=0)")
        return
    end

    state.ai_busy = true
    state.ai_busy_since_ms = now
    state.talking_until = 0
    state.active_job_id = job_id
    if is_manual then
        state.manual_click_job = job_id
    end
    refresh_sprite(now)
    remember_key(cand.key)
end

function on_init()
    local mode = widget.get_mode and widget.get_mode() or "assistant"
    local now = widget.now_ms()
    reset_idle_pose(now)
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
    local now = widget.now_ms()
    state.last_mpris = ev
    local was_active = state.music_playing or state.video_playing
    local media_kind = apply_mpris_state(ev)

    if not state.music_playing and not state.video_playing and not state.window_kind and was_active then
        reset_idle_pose(now)
    end
    refresh_sprite(now)

    if media_kind and ev.title and #ev.title > 0 then
        local title = trim(ev.title)
        local artist = trim(ev.artist)
        if media_kind == "music" and #artist == 0 and title:find(" %- ") then
            local a, t = title:match("^(.-) %- (.*)$")
            if a and t then artist = trim(a); title = trim(t) end
        end
        local sub = (#artist > 0) and artist or trim(ev.player)
        schedule_activity(media_kind, title, sub, "", DEBOUNCE_MUSIC_MS)
    elseif not media_kind and state.pending and
           (state.pending.kind == "music" or state.pending.kind == "video") then
        state.pending = nil
    end
end

function on_window(ev)
    local now = widget.now_ms()
    local title = trim(ev.title)
    local app_id = trim(ev.app_id)

    -- Empty title AND empty app_id means no active toplevel (desktop / minimized / closed)
    if #title == 0 and #app_id == 0 then
        state.window_kind = nil
        state.window_from_premid = false
        state.active_is_browser = false
        state.premid_kind = nil
        state.premid_until_ms = 0
        state.video_from_premid = false
        state.music_from_premid = false
        if state.mpris_from_browser and state.last_mpris then
            apply_mpris_state(state.last_mpris)
        else
            recompute_media_flags()
        end
        if not state.music_playing and not state.video_playing then
            state.pending = nil
            state.current = nil
        end
        reset_idle_pose(now)
        refresh_sprite(now)
        return
    end

    -- Ignorar nuestra propia superficie por seguridad
    if app_id == "kitsu-widget" or title == "kitsu-widget" then return end

    local prev_kind = state.window_kind
    local la = app_id:lower()
    state.active_is_browser = is_browser_app_id(la)
    state.window_from_premid = false

    local kind, label = classify_window(title, app_id)
    if kind == "code" or kind == "video" or kind == "colab" or kind == "music" then
        state.window_kind = kind
    else
        state.window_kind = nil
    end

    -- If leaving browser, drop stale browser-only PreMiD window overrides
    if not state.active_is_browser then
        state.premid_kind = nil
        state.premid_until_ms = 0
        state.video_from_premid = false
    elseif state.window_kind == nil and state.premid_kind and now < state.premid_until_ms then
        if state.premid_kind == "video" or state.premid_kind == "colab" or state.premid_kind == "code" then
            state.window_kind = state.premid_kind
            state.window_from_premid = true
        end
    end

    if state.mpris_from_browser and state.last_mpris then
        apply_mpris_state(state.last_mpris)
    else
        recompute_media_flags()
    end

    if prev_kind ~= nil and state.window_kind == nil then
        reset_idle_pose(now)
    end
    refresh_sprite(now)

    if kind and kind ~= "web" then
        schedule_activity(kind, title, label or app_id, "", DEBOUNCE_WINDOW_MS)
    elseif kind == "web" then
        schedule_activity("web", title, label or app_id, "", DEBOUNCE_WINDOW_MS)
    else
        if state.pending and state.pending.kind ~= "music" then
            state.pending = nil
        end
        if not state.music_playing and not state.video_playing then
            state.current = nil
        end
    end
end

function on_premid(ev)
    local now = widget.now_ms()
    local act = trim(ev.activity):lower()
    if act == "" then act = "web" end

    if act == "idle" or act == "paused" then
        state.premid_kind = nil
        state.premid_until_ms = 0
        state.music_from_premid = false
        state.video_from_premid = false
        if state.window_from_premid then
            state.window_kind = nil
            state.window_from_premid = false
        end
        if state.mpris_from_browser and state.last_mpris then
            apply_mpris_state(state.last_mpris)
        else
            recompute_media_flags()
        end
        if not state.music_playing and not state.video_playing and not state.window_kind then
            reset_idle_pose(now)
        end
        refresh_sprite(now)
        return
    end

    if act == "music" then
        state.premid_kind = "music"
        state.premid_until_ms = now + PREMID_TTL_MS
        state.music_from_premid = true
        state.video_from_premid = false
        if state.mpris_from_browser and state.last_mpris then
            apply_mpris_state(state.last_mpris)
        else
            recompute_media_flags()
        end
        refresh_sprite(now)
        schedule_activity("music", ev.title, ev.subtitle, ev.url, DEBOUNCE_MUSIC_MS)
        return
    end

    -- Ignore non-music background browser tab events when a non-browser app (e.g. VSCodium) has focus
    if not state.active_is_browser then
        return
    end

    if act == "series" or act == "anime" or act == "video" then
        state.premid_kind = "video"
        state.premid_until_ms = now + PREMID_TTL_MS
        state.window_kind = "video"
        state.window_from_premid = true
        state.video_from_premid = true
        state.music_from_premid = false
    elseif act == "colab" then
        state.premid_kind = "colab"
        state.premid_until_ms = now + PREMID_TTL_MS
        state.window_kind = "colab"
        state.window_from_premid = true
        state.video_from_premid = false
    elseif act == "code" then
        state.premid_kind = "code"
        state.premid_until_ms = now + PREMID_TTL_MS
        state.window_kind = "code"
        state.window_from_premid = true
        state.video_from_premid = false
    else
        -- Regular "web" tab: clear previous PreMiD overrides
        state.premid_kind = nil
        state.premid_until_ms = 0
        state.music_from_premid = false
        state.video_from_premid = false
        if state.window_from_premid then
            state.window_kind = nil
            state.window_from_premid = false
        end
        if not state.music_playing and not state.video_playing and not state.window_kind then
            reset_idle_pose(now)
        end
    end

    if state.mpris_from_browser and state.last_mpris then
        apply_mpris_state(state.last_mpris)
    else
        recompute_media_flags()
    end
    refresh_sprite(now)
    schedule_activity(act, ev.title, ev.subtitle ~= "" and ev.subtitle or ev.app, ev.url, DEBOUNCE_WINDOW_MS)
end

function on_tick(now)
    if state.talking_until > 0 and now >= state.talking_until then
        state.talking_until = 0
        state.bubble_visible = false
        refresh_sprite(now)
    end

    -- Expire stale PreMiD overrides if browser tab stopped heartbeating
    if state.premid_until_ms > 0 and now >= state.premid_until_ms then
        state.premid_kind = nil
        state.premid_until_ms = 0
        state.music_from_premid = false
        state.video_from_premid = false
        if state.window_from_premid then
            state.window_kind = nil
            state.window_from_premid = false
        end
        if state.mpris_from_browser and state.last_mpris then
            apply_mpris_state(state.last_mpris)
        else
            recompute_media_flags()
        end
        if not state.music_playing and not state.video_playing and not state.window_kind then
            reset_idle_pose(now)
        end
        refresh_sprite(now)
    end

    -- Watchdog against lost EVT_AI_RESULT so ai_busy never deadlocks
    if state.ai_busy and state.ai_busy_since_ms > 0 and (now - state.ai_busy_since_ms) >= AI_WATCHDOG_MS then
        widget.log("WARN: watchdog timeout de IA alcanzado, limpiando ai_busy")
        state.ai_busy = false
        state.ai_busy_since_ms = 0
        state.active_job_id = 0
        state.manual_click_job = 0
        refresh_sprite(now)
    end

    local is_truly_idle = (not state.music_playing) and (not state.video_playing) and
                          (state.window_kind == nil or state.window_kind == "music")
    if is_truly_idle and (now - state.last_collab_ms) >= IDLE_REST_POSE_MS then
        state.last_collab_ms = now
        IDLE_REST_IDX = (IDLE_REST_IDX % #IDLE_REST_CYCLE) + 1
        state.idle_collab_state = IDLE_REST_CYCLE[IDLE_REST_IDX]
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
    state.ai_busy_since_ms = 0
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
        local is_truly_idle = (not state.music_playing) and (not state.video_playing) and
                              (state.window_kind == nil or state.window_kind == "music")
        if is_truly_idle then
            IDLE_REST_IDX = (IDLE_REST_IDX % #IDLE_REST_CYCLE) + 1
            state.idle_collab_state = IDLE_REST_CYCLE[IDLE_REST_IDX]
            state.last_collab_ms = now
            refresh_sprite(now)
        end
        if state.current and not state.ai_busy then
            state.last_comment_ms = now
            dispatch_ai(state.current, true)
        end
    end
end

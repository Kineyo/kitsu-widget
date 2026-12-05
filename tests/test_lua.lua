-- Pure Lua 5.3 unit tests for Kitsu modules & regression fixes
package.path = "./lib/?.lua;./lib/skills/?.lua;./lua/?.lua;" .. package.path

os.setlocale("C", "numeric")
local json = require("json")

local function assert_eq(a, b, msg)
    if a ~= b then
        error(string.format("%s: expected '%s', got '%s'", msg or "assert_eq", tostring(b), tostring(a)), 2)
    end
end

-- 1. JSON encode/decode roundtrip, escapes, surrogates, NaN/Inf, locale safety
do
    local obj = {
        name = "kitsu",
        version = 2.5,
        active = true,
        ctrl = "a\bb\fc\nd\re\tf\001",
        nan_val = 0 / 0,
        inf_val = math.huge,
        ninf_val = -math.huge,
    }
    local encoded = json.encode(obj)
    assert(encoded:find('"nan_val":null', 1, true), "NaN must encode to null")
    assert(encoded:find('"inf_val":null', 1, true), "+Inf must encode to null")
    assert(encoded:find('"ninf_val":null', 1, true), "-Inf must encode to null")
    assert(encoded:find("\\b", 1, true), "must escape backspace")
    assert(encoded:find("\\f", 1, true), "must escape formfeed")
    assert(encoded:find("\\u0001", 1, true), "must escape control chars")
    assert(encoded:find("2.5", 1, true), "float must use dot decimal")

    local decoded = json.decode(encoded)
    assert_eq(decoded.name, "kitsu", "decoded name")
    assert_eq(decoded.version, 2.5, "decoded float")
    assert_eq(decoded.active, true, "decoded bool")
    assert_eq(decoded.ctrl, "a\bb\fc\nd\re\tf\001", "decoded control chars")
    assert_eq(decoded.nan_val, json.null, "decoded nan_val")
    assert_eq(decoded.inf_val, json.null, "decoded inf_val")
    assert_eq(decoded.ninf_val, json.null, "decoded ninf_val")

    -- UTF-16 surrogate pair U+1F680 (rocket): \uD83D\uDE80 -> F0 9F 9A 80
    local emoji = json.decode('"\\uD83D\\uDE80"')
    assert_eq(emoji, "\xF0\x9F\x9A\x80", "UTF-16 surrogate pair decoding")
end

-- 2. Lua 5.3+ math compatibility (no math.pow / math.atan2 dependency)
do
    local ease = 1 - (1 - 0.5) ^ 3
    assert_eq(ease, 0.875, "cubic ease power operator")
    local atan2 = math.atan2 or math.atan
    assert(math.abs(atan2(1, 0) - (math.pi / 2)) < 1e-6, "atan2/atan compatibility")
end

-- 3. Path traversal & header markdown pattern regression checks
do
    local function is_valid_theme_id(id)
        return type(id) == "string" and id:match("^[A-Za-z0-9_%-]+$") ~= nil
    end
    assert_eq(is_valid_theme_id("navi_lain"), true, "valid theme id")
    assert_eq(is_valid_theme_id("../../etc/passwd"), false, "reject traversal id")
    assert_eq(is_valid_theme_id("bad/theme"), false, "reject slash in theme id")

    local md = "# Titulo\n## Sub\n### Nota"
    local normalized = "\n" .. md
    normalized = normalized:gsub("\n###%s+([^\n]+)", "\n<h3>%1</h3>")
                           :gsub("\n##%s+([^\n]+)", "\n<h2>%1</h2>")
                           :gsub("\n#%s+([^\n]+)", "\n<h1>%1</h1>")
                           :sub(2)
    assert_eq(normalized, "<h1>Titulo</h1>\n<h2>Sub</h2>\n<h3>Nota</h3>", "markdown headers conversion")
end

-- 4. Comprehensive unit tests for lua/brain.lua with mocked widget host API
do
    local function load_brain()
        local clock_ms = 1000
        local job_seq = 0
        local mock = {
            last_state = nil,
            state_history = {},
            last_say = nil,
            bubble_hidden = false,
            ai_requests = {},
            logs = {},
            request_ai_override = nil,
        }
        local host_widget = {
            set_state = function(st)
                mock.last_state = st
                table.insert(mock.state_history, st)
            end,
            say = function(text)
                mock.last_say = text
                mock.bubble_hidden = false
            end,
            hide_bubble = function()
                mock.bubble_hidden = true
            end,
            request_ai = function(req)
                if mock.request_ai_override then
                    return mock.request_ai_override(req)
                end
                job_seq = job_seq + 1
                table.insert(mock.ai_requests, { id = job_seq, req = req })
                return job_seq
            end,
            now_ms = function()
                return clock_ms
            end,
            log = function(msg)
                table.insert(mock.logs, msg)
            end,
            get_mode = function()
                return "assistant"
            end,
            toggle_mode = function() end,
        }
        local env = setmetatable({ widget = host_widget }, { __index = _G })
        local chunk, err = loadfile("./lua/brain.lua", "t", env)
        assert(chunk, "failed to load lua/brain.lua: " .. tostring(err))
        chunk()
        env.on_init()
        return env, mock, function(delta_ms)
            clock_ms = clock_ms + delta_ms
            return clock_ms
        end
    end

    -- (a) YouTube / Netflix / Twitch video + browser MPRIS Playing -> "video", NOT "music"
    do
        local b, m = load_brain()
        b.on_window({ title = "Building a Kernel - YouTube — Mozilla Firefox", app_id = "firefox" })
        assert_eq(m.last_state, "video", "YouTube window must be video")
        b.on_mpris({
            status = "Playing",
            title = "Building a Kernel",
            artist = "Creator",
            album = "",
            player = "Mozilla Firefox",
            bus_name = "firefox.instance1234",
        })
        assert_eq(m.last_state, "video", "YouTube + browser MPRIS must stay video, not music")

        b.on_window({ title = "Stranger Things - Netflix — Chromium", app_id = "chromium" })
        b.on_mpris({
            status = "Playing",
            title = "Stranger Things",
            artist = "",
            album = "",
            player = "Chromium",
            bus_name = "chromium.instance99",
        })
        assert_eq(m.last_state, "video", "Netflix + browser MPRIS must be video")

        b.on_window({ title = "Linux Dev Stream - Twitch — Brave", app_id = "brave-browser" })
        b.on_mpris({
            status = "Playing",
            title = "Linux Dev Stream",
            artist = "",
            album = "",
            player = "Brave",
            bus_name = "chromium.instance100",
        })
        assert_eq(m.last_state, "video", "Twitch + browser MPRIS must be video")
    end

    -- (b) mpv / vlc video + MPRIS Playing -> "video", NOT "music"
    do
        local b, m = load_brain()
        b.on_mpris({
            status = "Playing",
            title = "anime_ep01.mkv",
            artist = "",
            album = "",
            player = "mpv",
            bus_name = "mpv",
        })
        assert_eq(m.last_state, "video", "mpv MPRIS must be video, not music")

        b.on_mpris({
            status = "Stopped",
            title = "",
            artist = "",
            album = "",
            player = "mpv",
            bus_name = "mpv",
        })
        b.on_mpris({
            status = "Playing",
            title = "lecture.mp4",
            artist = "",
            album = "",
            player = "VLC media player",
            bus_name = "vlc",
        })
        assert_eq(m.last_state, "video", "vlc MPRIS must be video, not music")
    end

    -- (c) Google Colab / .ipynb -> "colab" ("collab_laptop"), distinct from idle
    do
        local b, m, advance = load_brain()
        b.on_window({ title = "train_llm.ipynb - Colaboratory — Mozilla Firefox", app_id = "firefox" })
        assert_eq(m.last_state, "collab_laptop", "Google Colab window must map to collab_laptop")

        b.on_window({ title = "analysis.ipynb - JupyterLab — Chromium", app_id = "chromium" })
        assert_eq(m.last_state, "collab_laptop", ".ipynb / Jupyter window must map to collab_laptop")

        -- Return to idle and advance clock: idle must not randomly enter collab_laptop
        b.on_window({ title = "", app_id = "" })
        assert_eq(m.last_state, "idle", "empty window returns to idle")
        for _ = 1, 10 do
            local now = advance(30000)
            b.on_tick(now)
            assert(m.last_state ~= "collab_laptop", "idle rotation must reserve collab_laptop for Colab")
        end
    end

    -- (d) VSCodium (even with colab_youtube_max.c in title) -> "coding" / "music_coding" with Spotify
    do
        local b, m = load_brain()
        b.on_window({ title = "colab_youtube_max.c - kitsu-widget - VSCodium", app_id = "codium" })
        assert_eq(m.last_state, "coding", "VSCodium with misleading filename must be coding")

        b.on_mpris({
            status = "Playing",
            title = "Bad Apple",
            artist = "Alstroemeria Records",
            album = "",
            player = "Spotify",
            bus_name = "spotify",
        })
        assert_eq(m.last_state, "music_coding", "VSCodium + Spotify must be music_coding")
    end

    -- (e) Empty EVT_WINDOW (closing/minimizing all windows) -> transitions back to "idle" cleanly
    do
        local b, m = load_brain()
        b.on_window({ title = "main.c - VSCodium", app_id = "codium" })
        assert_eq(m.last_state, "coding", "precondition: coding")
        b.on_window({ title = "", app_id = "" })
        assert_eq(m.last_state, "idle", "empty EVT_WINDOW must transition cleanly to idle")
    end

    -- (f) Background browser PreMiD tab must NOT clobber focused VSCodium; "web" PreMiD clears window_kind
    do
        local b, m = load_brain()
        b.on_window({ title = "brain.lua - kitsu-widget - VSCodium", app_id = "codium" })
        assert_eq(m.last_state, "coding", "precondition: focused VSCodium")

        b.on_premid({
            activity = "video",
            title = "Background Video",
            subtitle = "YouTube",
            url = "https://www.youtube.com/watch?v=dQw4w9WgXcQ",
            app = "Firefox",
        })
        assert_eq(m.last_state, "coding", "background browser PreMiD must not clobber focused VSCodium")

        -- Now focus browser, set video via PreMiD, then clear with "web" PreMiD
        b.on_window({ title = "Mozilla Firefox", app_id = "firefox" })
        b.on_premid({
            activity = "video",
            title = "Foreground Video",
            subtitle = "YouTube",
            url = "https://www.youtube.com/watch?v=abc123",
            app = "Firefox",
        })
        assert_eq(m.last_state, "video", "foreground browser video PreMiD -> video")
        b.on_premid({
            activity = "web",
            title = "DuckDuckGo",
            subtitle = "Navegador",
            url = "https://duckduckgo.com",
            app = "Firefox",
        })
        assert_eq(m.last_state, "idle", "web PreMiD while browser focused must clear window_kind to idle")
    end

    -- (g) ai_busy watchdog clears after timeout when no on_ai_result arrives
    do
        local b, m, advance = load_brain()
        b.on_window({ title = "main.c - kitsu-widget - VSCodium", app_id = "codium" })
        local t1 = advance(25000) -- past 20s window debounce
        b.on_tick(t1)
        assert_eq(#m.ai_requests, 1, "first AI job should be dispatched after debounce")

        -- Simulate missing on_ai_result: click immediately while ai_busy is true should NOT dispatch
        b.on_click({ button = 1, pressed = false, was_drag = false, on_bubble = false })
        assert_eq(#m.ai_requests, 1, "should not dispatch duplicate job while ai_busy is active")

        -- Advance past 35s watchdog timeout and tick
        local t2 = advance(40000)
        b.on_tick(t2)

        -- Manual click should now dispatch a new job because watchdog cleared ai_busy
        b.on_click({ button = 1, pressed = false, was_drag = false, on_bubble = false })
        assert_eq(#m.ai_requests, 2, "ai_busy watchdog must clear stuck state after >35s timeout")
    end
end

print("[test_lua] ALL LUA TESTS PASSED")

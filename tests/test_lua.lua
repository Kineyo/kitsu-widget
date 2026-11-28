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

print("[test_lua] ALL LUA TESTS PASSED")

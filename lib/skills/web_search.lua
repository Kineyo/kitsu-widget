----------------------------------------------------------------------
-- lib/skills/web_search.lua  –  Habilidad de Busqueda Web (Cero Emojis)
----------------------------------------------------------------------
local lgi  = require("lgi")
local Gio  = lgi.Gio
local json = require("json")

local skill = {
    name = "web_search",
    description = "Busca informacion rapida en la web mediante DuckDuckGo Instant Answers.",
    params = { query = "string de busqueda" },
}

local function curl_get(argv, callback)
    local ok, sub = pcall(Gio.Subprocess.new, argv,
        Gio.SubprocessFlags.STDOUT_PIPE + Gio.SubprocessFlags.STDERR_SILENCE)
    if not ok or not sub then
        callback(false, "")
        return
    end
    sub:communicate_utf8_async(nil, nil, function(s, res)
        local ok_fin, stdout = pcall(function() return s:communicate_utf8_finish(res) end)
        callback(ok_fin and stdout ~= nil and #stdout > 0, stdout or "")
    end)
end

function skill.run(args, callback)
    local q = type(args) == "table" and (args.query or args.q) or tostring(args)
    if not q or #q == 0 then
        callback(false, "Consulta vacia")
        return
    end

    local encoded = q:gsub("[^%w _~%.%-]", function(c)
        return string.format("%%%02X", string.byte(c))
    end):gsub(" ", "+")

    local url = "https://api.duckduckgo.com/?q=" .. encoded .. "&format=json&no_html=1&skip_disambig=1"
    curl_get({ "curl", "-s", "-m", "8", url }, function(ok, body)
        if ok and #body > 0 then
            local ok_d, d = pcall(json.decode, body)
            if ok_d and d then
                local answer = d.Answer and #d.Answer > 0 and d.Answer or nil
                local abstract = d.AbstractText and #d.AbstractText > 0 and d.AbstractText or nil
                local source_url = d.AbstractURL or nil

                if answer or abstract then
                    local out = string.format("**[Busqueda Web: %s]**\n%s\n%s",
                        q, answer or abstract, source_url and ("Fuente: " .. source_url) or "")
                    callback(true, out)
                    return
                end
            end
        end

        local fallback_url = "https://html.duckduckgo.com/html/?q=" .. encoded
        curl_get({ "curl", "-s", "-m", "8", "-A", "Mozilla/5.0", fallback_url }, function(f_ok, html)
            if f_ok and #html > 0 then
                local snippets = {}
                for raw_snip in html:gmatch('<a%s+class="result__snippet[^"]*"[^>]*>(.-)</a>') do
                    local clean = raw_snip:gsub("<[^>]+>", ""):gsub("%s+", " "):gsub("^%s+", ""):gsub("%s+$", "")
                    if #clean > 0 then
                        snippets[#snippets + 1] = "- " .. clean
                        if #snippets >= 3 then break end
                    end
                end
                if #snippets > 0 then
                    callback(true, string.format("**[Resultados Web: %s]**\n%s", q, table.concat(snippets, "\n")))
                    return
                end
            end
            callback(true, string.format("[Busqueda Web] No se encontraron resultados directos para: *%s*", q))
        end)
    end)
end

return skill

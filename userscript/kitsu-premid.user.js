// ==UserScript==
// @name         Kitsu PreMiD Sensor Bridge
// @namespace    https://github.com/kitsu-widget
// @version      2.0.0
// @description  Envia actividad del navegador (YouTube, Colab, Netflix, Anime, Twitch, Spotify, GitHub) al socket local de kitsu-widget
// @match        *://music.youtube.com/*
// @match        *://www.youtube.com/*
// @match        *://youtube.com/*
// @match        *://m.youtube.com/*
// @match        *://colab.research.google.com/*
// @match        *://colab.sandbox.google.com/*
// @match        *://colab.google/*
// @match        *://www.kaggle.com/*
// @match        *://kaggle.com/*
// @match        *://www.netflix.com/*
// @match        *://netflix.com/*
// @match        *://www.crunchyroll.com/*
// @match        *://crunchyroll.com/*
// @match        *://*.animeflv.net/*
// @match        *://www.primevideo.com/*
// @match        *://primevideo.com/*
// @match        *://www.disneyplus.com/*
// @match        *://disneyplus.com/*
// @match        *://play.max.com/*
// @match        *://www.hbomax.com/*
// @match        *://www.twitch.tv/*
// @match        *://twitch.tv/*
// @match        *://vimeo.com/*
// @match        *://www.vimeo.com/*
// @match        *://kick.com/*
// @match        *://open.spotify.com/*
// @match        *://github.com/*
// @grant        GM_xmlhttpRequest
// @connect      127.0.0.1
// @run-at       document-idle
// ==/UserScript==

(function () {
    "use strict";

    const ENDPOINT = "http://127.0.0.1:9932/event";
    const TOKEN = ""; // Optional: set if KITSU_PREMID_TOKEN is configured
    const HEARTBEAT_MS = 15000;

    let lastPayload = "";
    let lastSentAt = 0;

    function isMediaPlaying() {
        const mediaEls = document.querySelectorAll("video, audio");
        if (mediaEls.length === 0) return null;
        for (const el of mediaEls) {
            if (!el.paused && !el.ended && el.readyState >= 2) {
                return true;
            }
        }
        return false;
    }

    function detectActivity() {
        const host = location.hostname.toLowerCase();
        const path = location.pathname.toLowerCase();
        const url = location.href;
        let title = (document.title || "").trim();
        let subtitle = "";
        let activity = "web";
        let app = host;

        if (host.includes("music.youtube.com")) {
            app = "YouTube Music";
            const tEl = document.querySelector("ytmusic-player-bar .title");
            const aEl = document.querySelector("ytmusic-player-bar .byline");
            if (tEl && tEl.textContent) title = tEl.textContent.trim();
            if (aEl && aEl.textContent) subtitle = aEl.textContent.split("•")[0].trim();
            const playing = isMediaPlaying();
            activity = playing === false ? "paused" : "music";
        } else if (host.includes("open.spotify.com")) {
            app = "Spotify Web";
            const pauseBtn = document.querySelector('[data-testid="control-button-playpause"][aria-label*="Pause"], [data-testid="control-button-playpause"][aria-label*="Pausar"]');
            const playing = pauseBtn ? true : isMediaPlaying();
            activity = playing === true ? "music" : "paused";
        } else if (
            host.includes("colab.research.google.com") ||
            host.includes("colab.sandbox.google.com") ||
            host === "colab.google" ||
            host.endsWith(".colab.google")
        ) {
            activity = "colab";
            app = "Google Colab";
            title = title.replace(/\s*-\s*Colab\s*$/i, "").trim() || "Notebook Colab";
            subtitle = "Notebook Jupyter";
        } else if (host === "kaggle.com" || host.endsWith(".kaggle.com")) {
            if (path.includes("/code/") || path.includes("/edit")) {
                activity = "colab";
                app = "Kaggle";
                subtitle = "Notebook Kaggle";
            } else {
                activity = "web";
                app = "Kaggle";
            }
        } else if (host.includes("crunchyroll") || host.includes("animeflv")) {
            app = host.includes("crunchyroll") ? "Crunchyroll" : "AnimeFLV";
            const playing = isMediaPlaying();
            activity = playing === false ? "paused" : "anime";
        } else if (
            host.includes("netflix") ||
            host.includes("primevideo") ||
            host.includes("disneyplus") ||
            host.includes("play.max.com") ||
            host.includes("hbomax")
        ) {
            app = host;
            const playing = isMediaPlaying();
            activity = playing === false ? "paused" : "series";
        } else if (host.includes("twitch.tv") || host.includes("kick.com") || host.includes("vimeo.com")) {
            app = host.includes("twitch.tv") ? "Twitch" : (host.includes("kick.com") ? "Kick" : "Vimeo");
            const playing = isMediaPlaying();
            activity = playing === false ? "paused" : "video";
        } else if (host.includes("youtube.com")) {
            app = "YouTube";
            title = title.replace(/\s*-\s*YouTube\s*$/i, "").trim();
            const isVideoRoute = path.startsWith("/watch") || path.startsWith("/shorts/") || path.startsWith("/live/");
            const playing = isMediaPlaying();
            if (playing === true) {
                activity = "video";
            } else if (isVideoRoute) {
                activity = playing === false ? "paused" : "video";
            } else {
                activity = "web";
            }
        } else if (host.includes("github.com")) {
            activity = "code";
            app = "GitHub";
        }

        return { activity, title, subtitle, url, app };
    }

    function postPayload(serialized, onSuccess) {
        const headers = { "Content-Type": "application/json" };
        if (TOKEN) headers["X-Kitsu-Token"] = TOKEN;

        if (typeof GM_xmlhttpRequest === "function") {
            GM_xmlhttpRequest({
                method: "POST",
                url: ENDPOINT,
                headers,
                data: serialized,
                timeout: 3000,
                onload: (res) => {
                    if (res && res.status >= 200 && res.status < 300) {
                        if (onSuccess) onSuccess();
                    } else {
                        lastPayload = "";
                    }
                },
                onerror: () => {
                    lastPayload = "";
                },
                ontimeout: () => {
                    lastPayload = "";
                }
            });
            return;
        }

        fetch(ENDPOINT, {
            method: "POST",
            headers,
            body: serialized,
            keepalive: true
        })
            .then((res) => {
                if (res && res.ok) {
                    if (onSuccess) onSuccess();
                } else {
                    lastPayload = "";
                }
            })
            .catch(() => {
                lastPayload = "";
            });
    }

    function sendUpdate(force) {
        if (document.hidden && !force) return;
        const data = detectActivity();
        if (!data.title && data.activity !== "idle" && data.activity !== "paused") return;

        const serialized = JSON.stringify(data);
        const now = Date.now();
        if (!force && serialized === lastPayload && (now - lastSentAt) < HEARTBEAT_MS) {
            return;
        }

        postPayload(serialized, () => {
            lastPayload = serialized;
            lastSentAt = Date.now();
        });
    }

    function sendClear(reason) {
        const payload = JSON.stringify({
            activity: reason || "idle",
            title: "",
            subtitle: "",
            url: location.href,
            app: location.hostname
        });
        lastPayload = "";
        postPayload(payload, null);
    }

    setTimeout(() => sendUpdate(false), 1200);
    setInterval(() => sendUpdate(false), 4000);

    const titleEl = document.querySelector("title");
    if (titleEl) {
        new MutationObserver(() => sendUpdate(false)).observe(titleEl, {
            childList: true,
            characterData: true,
            subtree: true
        });
    }

    document.addEventListener("play", () => sendUpdate(true), true);
    document.addEventListener("pause", () => sendUpdate(true), true);
    document.addEventListener("ended", () => sendClear("paused"), true);
    document.addEventListener("visibilitychange", () => {
        if (!document.hidden) {
            sendUpdate(true);
        }
    });
    window.addEventListener("pagehide", () => sendClear("idle"));
    window.addEventListener("beforeunload", () => sendClear("idle"));
})();

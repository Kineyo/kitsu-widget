// ==UserScript==
// @name         Kitsu PreMiD Sensor Bridge
// @namespace    https://github.com/kitsu-widget
// @version      1.0.0
// @description  Envia actividad del navegador (YouTube, Colab, Netflix, Anime, GitHub) al socket local de kitsu-widget
// @match        *://music.youtube.com/*
// @match        *://www.youtube.com/*
// @match        *://colab.research.google.com/*
// @match        *://www.netflix.com/*
// @match        *://www.crunchyroll.com/*
// @match        *://*.animeflv.net/*
// @match        *://www.primevideo.com/*
// @match        *://www.disneyplus.com/*
// @match        *://www.twitch.tv/*
// @match        *://github.com/*
// @grant        none
// @run-at       document-idle
// ==/UserScript==

(function () {
    "use strict";

    const ENDPOINT = "http://127.0.0.1:9932/event";
    let lastPayload = "";

    function detectActivity() {
        const host = location.hostname;
        const url = location.href;
        let title = document.title || "";
        let subtitle = "";
        let activity = "web";
        let app = host;

        if (host.includes("music.youtube.com")) {
            activity = "music";
            app = "YouTube Music";
            const tEl = document.querySelector("ytmusic-player-bar .title");
            const aEl = document.querySelector("ytmusic-player-bar .byline");
            if (tEl && tEl.textContent) title = tEl.textContent.trim();
            if (aEl && aEl.textContent) subtitle = aEl.textContent.split("•")[0].trim();
        } else if (host.includes("colab.research.google.com")) {
            activity = "colab";
            app = "Google Colab";
            title = title.replace(/\s*-\s*Colab\s*$/i, "").trim();
            subtitle = "Notebook Jupyter";
        } else if (host.includes("crunchyroll") || host.includes("animeflv")) {
            activity = "anime";
            app = host.includes("crunchyroll") ? "Crunchyroll" : "AnimeFLV";
        } else if (host.includes("netflix") || host.includes("primevideo") || host.includes("disneyplus")) {
            activity = "series";
            app = host;
        } else if (host.includes("youtube.com")) {
            activity = "web";
            app = "YouTube";
            title = title.replace(/\s*-\s*YouTube\s*$/i, "").trim();
        } else if (host.includes("github.com")) {
            activity = "code";
            app = "GitHub";
        }

        return { activity, title, subtitle, url, app };
    }

    function sendUpdate() {
        const data = detectActivity();
        if (!data.title) return;
        const serialized = JSON.stringify(data);
        if (serialized === lastPayload) return;
        lastPayload = serialized;

        fetch(ENDPOINT, {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: serialized,
            keepalive: true
        }).catch(() => {});
    }

    setTimeout(sendUpdate, 1500);
    setInterval(sendUpdate, 4000);
    const titleEl = document.querySelector("title");
    if (titleEl) {
        new MutationObserver(sendUpdate).observe(titleEl, { childList: true });
    }
})();

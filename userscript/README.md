# Puente de Navegador PreMiD (`userscript/`)

Userscript ligero que reporta en tiempo real la actividad de pestañas web compatibles al sensor local [`../src/sensor_premid.c`](../src/sensor_premid.c) de `bin/kitsu-widget`.

---

## Archivo

- [`kitsu-premid.user.js`](kitsu-premid.user.js): Script compatible con Tampermonkey / Violentmonkey.

## Sitios Soportados

- Música: `music.youtube.com` (`activity: "music"`)
- Video / Series / Anime: `www.youtube.com`, `www.netflix.com`, `www.crunchyroll.com`, `*.animeflv.net`, `www.primevideo.com`, `www.disneyplus.com`, `www.twitch.tv`
- Código / Notebooks: `colab.research.google.com` (`activity: "colab"`), `github.com` (`activity: "code"`)

## Endpoint y Formato JSON

Envía peticiones `POST http://127.0.0.1:9932/event` (configurable en el motor vía `KITSU_PREMID_PORT`) cuando cambia el título o cada 4 segundos:
```json
{
  "activity": "music",
  "title": "Titulo detectado",
  "subtitle": "Artista o contexto",
  "url": "https://...",
  "app": "YouTube Music"
}
```

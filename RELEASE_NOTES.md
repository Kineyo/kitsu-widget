# Notas de Lanzamiento / Release Notes: Kitsu Desktop AI & Media Suite

**Versión actual:** `v4.0.0` (Diciembre 2026)  
**Arquitectura:** Motor Unificado en **Blood v0.0.29** (`workspace.blood`, `pkg/kitsu_*`, `app/kitsu`) + Shims C FFI (`Wayland` / `GTK3`)  
**Licencia:** MIT  
**Repositorio Oficial:** [https://github.com/Kineyo/kitsu-widget](https://github.com/Kineyo/kitsu-widget)

---

## v4.0.0 (Diciembre 2026)

### 1. Motor Unificado en Blood v0.0.29 (`pkg/kitsu_*` + `app/kitsu`)
- **Arquitectura consolidada:** Reemplaza la división anterior C11 + Lua/GTK3 por un binario nativo único (`bin/kitsu`) compilado con **Blood v0.0.29**, `clang` y `lld`, eliminando las dependencias de `lua53`, `lua-lgi` y `cmake` en el paquete principal.
- **Wayland Layer-Shell + GTK3:** Mantiene soporte nativo para `zwlr_layer_shell_v1` en capa `OVERLAY` (con *click-through* estricto vía `wl_surface_set_input_region`) y `gtk-layer-shell`.

### 2. 20 Estados Flow y Politica de Altura Coherente
- **Catálogo ampliado a 20 estados:** Incluye estados contextuales (`idle`, `music`, `video`, `coding`, `music_coding`, `collab_laptop`, `collab_phone`, `collab_book`, `gaming`, `browsing`, `writing`, `terminal`, `coffee`), física (`dragged`, `falling`, `walking`) y expresiones reactivas (`sleepy`, `happy`, `surprised`, `error`) con variantes superpuestas `blink` y `talking`.
- **Altura coherente (`y_floor = 476`):** Todos los sprites `512x512` normalizan poses sentadas (`328px`) y poses de pie (`420px`) sobre una misma línea de piso, verificada automáticamente por `./bin/kitsu sprites-process --verify assets/states`.

### 3. Letras LRC Sincronizadas y Telemetria Reactiva con IA
- **Letras en tiempo real:** Sincronización `.lrc` vía LRCLIB acoplada al monitor MPRIS2 (`sd-bus`) y puente navegador PreMiD (`127.0.0.1:9932`).
- **Telemetría + Comentarios de IA:** Lectura periódica de clima, divisas (`USD`, `EUR`), criptomonedas (`BTC`, `ETH`, `SOL`) y estado del sistema con comentarios breves generados por `LFM3-1.7B` (ej. `"11° afuera, deberias abrigarte!"`) y respaldo offline determinista.

### 4. Politicas de Rendimiento, Seguridad e Infraestructura
- **Límites estrictos:** `llama-server` en `127.0.0.1:9931` limitado a **3 núcleos** (`-t 3 -tb 3`), **`nice -n 15`**, `PR_SET_PDEATHSIG` y `--reasoning off --reasoning-budget 0`.
- **Cero emojis y cero "Pensando...":** Cumplimiento estricto verificado en CI (`.github/workflows/ci.yml`).
- **Soporte completo de Shells y Empaquetado:** Documentación para Bash, Zsh, Fish, Nushell y PowerShell (`~/.blood/bin` en `PATH`), unidad `systemd --user`, archivo `.desktop`, `SECURITY.md`, `CHANGELOG.md` y `.editorconfig`.

---

## v3.0.0 (Noviembre 2026)

### Resumen
- Motor nativo C11 Wayland `zwlr_layer_shell_v1` (`bin/kitsu-widget`) junto a la suite Lua 5.3 / GTK3.
- Integración de `LiquidAI/LFM3-1.7B-Q4_K_M.gguf` con `llama-server` en `127.0.0.1:9931`, tope de 3 núcleos y `nice -n 15`.
- Eliminación completa de `"Pensando..."` y física de alzado al tocar (`dragged.png`, `falling.png`, `walking.png`).
- Endurecimiento de seguridad: eliminación de `bash -c`, permisos `0600` en `secrets.json` y validación anti-Zip-Slip.

---

## v2.4.1 (Noviembre 2026)

### Resumen
- Sistema modular de temas (`default`, `navi_lain`, `template`) con conmutador claro/oscuro.
- Personalizador de avatar 1:1 (`lib/avatar_customizer.lua`) y empaquetado multiplataforma inicial.

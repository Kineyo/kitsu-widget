# Changelog

All notable changes to **Kitsu** are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

---

## [4.0.0] - 2026-12-31

### Added
- **Unified Blood v0.0.29 Engine (`workspace.blood`, `pkg/kitsu_*`, `app/kitsu`):**
  - Replaced the dual C11 + Lua/GTK3 split runtime with a unified native Blood v0.0.29 binary (`bin/kitsu`) backed by modular `pkg/kitsu_*` packages and thin C FFI shims (`wayland-client`, `gtk-3`, `gtk-layer-shell`, `libsystemd`, `libcurl`).
- **20 Flow States (`assets/states/`):**
  - Expanded character animation repertoire to 20 contextual, interactive, and emotional states (`idle`, `music`, `video`, `coding`, `music_coding`, `collab_laptop`, `collab_phone`, `collab_book`, `dragged`, `falling`, `walking`, `gaming`, `browsing`, `writing`, `terminal`, `sleepy`, `happy`, `surprised`, `error`, `coffee`) with `blink` and `talking` variant overlays.
- **Coherent Sitting vs Standing Height Policy:**
  - Normalized all `512x512` character sprites onto a shared `y_floor = 476` baseline with coherent seated (`328px`) and standing (`420px`) proportions, enforced in both `kitsu sprites-process --verify` and the live Wayland/GTK renderer.
- **Synced LRC Lyrics & Reactive Telemetry AI:**
  - Integrated synchronized LRCLIB `.lrc` lyrics playback alongside real-time system, crypto (USD, EUR, BTC/ETH/SOL), and weather telemetry with proactive AI commentary (e.g. `"11° afuera, deberias abrigarte!"`) and deterministic offline fallback.
- **Repository Infrastructure & CI:**
  - Added `.editorconfig`, `SECURITY.md`, `CHANGELOG.md`, GitHub issue/PR templates, `systemd --user` unit (`packaging/systemd/kitsu.service`), XDG desktop entry (`packaging/linux/kitsu.desktop`), and `.github/workflows/ci.yml`.
  - Expanded shell integration docs to cover Bash, Zsh, Fish, Nushell, and PowerShell with `~/.blood/bin` in `PATH`.

### Changed
- **Packaging & Release Pipeline:**
  - Updated `packaging/arch/PKGBUILD`, `packaging/README.md`, and `.github/workflows/release.yml` for Blood v0.0.29 native compilation (removing `lua53`, `lua-lgi`, and `cmake` runtime dependencies from the core Kitsu package).
- **Documentation:**
  - Rewrote `README.md`, `agents.md`, `CONTRIBUTING.md`, and `RELEASE_NOTES.md` for Kitsu v4.0.0 with strict zero-emoji and zero-thinking compliance.

---

## [3.0.0] - 2026-11-28

### Added
- Native C11 Wayland `zwlr_layer_shell_v1` OVERLAY engine (`bin/kitsu-widget`) with click-through (`wl_surface_set_input_region`).
- `LiquidAI/LFM3-1.7B-Q4_K_M.gguf` integration via `llama-server` on `127.0.0.1:9931` capped at 3 CPU cores and `nice -n 15`.
- Lift-on-touch, gravity fall, and walk-back physics (`dragged.png`, `falling.png`, `walking.png`).
- Event-driven `sd-bus` MPRIS2 sensor and PreMiD HTTP listener (`127.0.0.1:9932/event`).

### Security
- Eliminated `bash -c` string interpolation across `lib/text_popup.lua`, skills, and `lib/ai_engine.lua`.
- Enforced atomic `0600` permissions on `secrets.json`, path traversal guards, and two-phase Zip-Slip validation.

### Removed
- Removed all `"Pensando..."` indicators, animated thinking dots, and `--reasoning` output overhead.

---

## [2.4.1] - 2026-11-15

### Added
- Modular theme system (`themes/default`, `themes/navi_lain`, `themes/template`) with live light/dark contrast toggle.
- Avatar customizer (`lib/avatar_customizer.lua`) with 1:1 crop and corner geometry selector.
- Multiplatform packaging recipes (`packaging/arch`, `packaging/macos`, `packaging/windows`) and GitHub Actions release workflow.

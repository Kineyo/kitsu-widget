# AGENTS.md -- Developer & AI Agent Guide for Kitsu v4

> **Purpose:** Definitive technical reference for AI agents, contributors, and core developers working on, modifying, and building **Kitsu v4.0.0 (Blood v0.0.29)**.

---

## 1. Project Overview & Unified Architecture

Kitsu v4.0.0 is a lightweight desktop AI companion and media suite built on a **unified Blood v0.0.29 workspace** (`workspace.blood`), replacing the legacy v3 dual C11 + Lua/GTK3 split runtime. It produces a single native binary (`bin/kitsu`) backed by modular Blood packages (`pkg/kitsu_*`) and minimal C FFI shims, connected to `bin/llama-server` (`127.0.0.1:9931`) serving `models/LFM3-1.7B-Q4_K_M.gguf`.

Key capabilities:
1. **Unified Native Binary (`app/kitsu` -> `bin/kitsu`):**
   - Wayland `zwlr_layer_shell_v1` (`OVERLAY` / `TOP` layer) + GTK3 / `gtk-layer-shell` rendering with `wl_surface_set_input_region` click-through.
   - Lift-on-touch/hold, gravity fall, and walk-back physics (`dragged`, `falling`, `walking`).
   - Built-in CLI subcommands including sprite pipeline verification (`./bin/kitsu sprites-process --verify assets/states`).
2. **20 Flow States & Coherent Height Policy (`assets/states/`):**
   - 20 contextual, interactive, and emotional states (`idle`, `music`, `video`, `coding`, `music_coding`, `collab_laptop`, `collab_phone`, `collab_book`, `dragged`, `falling`, `walking`, `gaming`, `browsing`, `writing`, `terminal`, `sleepy`, `happy`, `surprised`, `error`, `coffee`) with `blink` and `talking` variant overlays.
   - Strict `512x512` normalization on `y_floor = 476` with coherent seated (`328px`) and standing (`420px`) heights.
3. **Synced LRC Lyrics & Reactive Telemetry AI:**
   - Event-driven MPRIS2 (`sd-bus`) + LRCLIB synchronized `.lrc` lyrics + PreMiD browser listener (`127.0.0.1:9932/event`).
   - Real-time weather, currency/crypto (`USD`, `EUR`, `BTC`, `ETH`, `SOL`), and system telemetry with reactive AI commentary (e.g. `"11° afuera, deberias abrigarte!"`) and deterministic offline fallback.

---

## 2. Workspace Layout

```text
.
├── workspace.blood               # Blood v0.0.29 workspace manifest
├── Makefile                      # Invokes Blood build + C FFI shims and test targets
├── app/
│   └── kitsu/                    # Main Blood executable package (bin/kitsu)
├── pkg/
│   ├── kitsu_core/               # Core config, secrets (0600), and event loop primitives
│   ├── kitsu_assets/             # 20 Flow states loader, sprite verification, physics
│   ├── kitsu_ai/                 # llama-server lifecycle, LFM3 completion, reactive commentary
│   ├── kitsu_sensors/            # MPRIS2 (sd-bus), PreMiD (:9932), LRCLIB, telemetry
│   ├── kitsu_skills/             # Vectorized skill execution
│   └── kitsu_ui/                 # Wayland layer-shell + GTK3/Cairo renderer
├── src/                          # Thin C FFI shims & legacy C11/C++ reference modules
├── assets/
│   ├── states/                   # 20 Flow states PNGs (512x512, y_floor=476) + manifest
│   ├── assistant/                # Lightweight fallback assistant PNGs
│   ├── sprites/                  # Compact widget sprites
│   └── icons/                    # Monochrome UI icons
├── bin/                          # Compiled binaries & launchers (kitsu, llama-server, kitsu-power)
├── models/                       # LFM3-1.7B-Q4_K_M.gguf (gitignored) & Modelfile
├── packaging/                    # Arch PKGBUILD, systemd user service, XDG .desktop, macOS/Windows
├── .github/                      # CI/release workflows and issue/PR templates
├── README.md                     # Public user & developer overview
├── agents.md                     # This technical reference
├── CONTRIBUTING.md               # Contribution & verification guide
├── CHANGELOG.md                  # Chronological changelog
├── RELEASE_NOTES.md              # Release notes (v4.0.0, v3.0.0, v2.4.1)
└── SECURITY.md                   # Security invariants & vulnerability reporting
```

---

## 3. Toolchain & Compilation

### Prerequisites (Ubuntu / Debian / Pop!_OS)
```bash
sudo apt-get update && sudo apt-get install -y \
    clang lld make pkg-config curl tar git \
    libwayland-bin libwayland-dev wayland-protocols \
    libgtk-3-dev libgtk-layer-shell-dev libsystemd-dev \
    libcurl4-openssl-dev zlib1g-dev
```

### Blood v0.0.29 Setup
Ensure `~/.blood/bin` is in `PATH`:
```bash
export PATH="$HOME/.blood/bin:$PATH"
blood --version   # Must report v0.0.29
```

### Build & Verify Commands
```bash
blood check
blood test
make all
./bin/kitsu sprites-process --verify assets/states
```

---

## 4. Verification & Audit Commands

- **Static type & borrow check:** `blood check`
- **Unit & integration tests:** `blood test`
- **Full build (Blood + C FFI):** `make all`
- **Shell syntax check:** `bash -n run.sh install.sh bin/kitsu-power bin/kitsu-avatar scripts/*.sh`
- **Sprite & coherent height verification:** `./bin/kitsu sprites-process --verify assets/states`
- **Zero `"Pensando..."` check:** `grep -rn -i 'pensando' pkg/ app/ src/ lib/ lua/`
- **Verify linked shared libraries:** `ldd bin/kitsu`

---

## 5. Architectural Invariants for Autonomous Agents

Agents modifying this repository **MUST** obey these rules:

### A. CPU Cores, Priority & Process Lifecycle
- **Max 3 CPU cores:** Every local `llama-server` invocation MUST clamp threads (`-t` and `-tb`) to `1..3` (default `3`).
- **Low Scheduling Priority (`nice -n 15`):** Always spawn `llama-server` with `nice -n 15` or `setpriority(PRIO_PROCESS, 0, 15)`.
- **No Orphaned Daemons:** On Linux, set `prctl(PR_SET_PDEATHSIG, SIGTERM)` in forked `llama-server` children and clean up on shutdown.

### B. Zero-Emoji & Zero-Thinking Policy
- **Zero Emojis:** Never insert Unicode emojis into UI labels, tooltips, notifications, terminal logs, or Markdown documentation. Use vector geometry and plain typographic tags.
- **Zero "Pensando..." / Thinking Output:**
  - Never display `"Pensando..."` bubbles or animated thinking dots.
  - Never transition to a `thinking` state; keep inference busy flags internal while preserving contextual Flow animations.
  - Always launch `llama-server` with `--reasoning off --reasoning-budget 0` so `LFM3-1.7B` writes directly to `message.content`.

### C. Coherent Height & 20 Flow States Policy
- All sprites in `assets/states/` MUST be `512x512` RGBA PNGs anchored on `y_floor = 476`.
- Seated poses (`328px` height) and standing poses (`420px` height) must maintain coherent proportions in both sprite assets and live rendering.
- Touching or holding button 1 on Kitsu MUST immediately lift her (`dragged`), and releasing MUST transition through `falling` and `walking` before resuming the active contextual state.

### D. Non-Blocking Event Loops
- Never block the Wayland/GTK3 main loop with synchronous network, D-Bus, or LLM I/O. Offload inference and telemetry fetches to worker threads or async channels.

### E. Security & Configuration Paths
- Store Cloud API keys exclusively in `~/.config/kitsu/secrets.json` with mode `0600`.
- Bind local `llama-server` (`:9931`) and PreMiD (`:9932`) strictly to `127.0.0.1`.
- Never use interpolated `bash -c` strings with untrusted window titles, media metadata, or web inputs; use vectorized process spawning.

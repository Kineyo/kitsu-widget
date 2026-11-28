<div align="center">

# 🦊 Kitsu — Desktop AI Companion & Media Suite

<img src="assets/banner.jpeg" alt="Kitsu Desktop AI Companion Avatar" width="800" style="border-radius: 10px; box-shadow: 0 10px 25px rgba(0,0,0,0.5);">


**Compañero de escritorio híbrido ultraligero con motor Wayland nativo en C11, suite GTK3/Cairo en Lua 5.3, inferencia local con `llama.cpp` + `LiquidAI/LFM3-1.7B` y animaciones PNG interactivas.**

[![OS Support](https://img.shields.io/badge/OS-Linux%20Wayland%2FX11%20%7C%20Windows%20%7C%20macOS-48b9c7.svg?style=for-the-badge&logo=linux&logoColor=white)](#-instalación-y-compilación-rápida)
[![Wayland](https://img.shields.io/badge/Wayland-zwlr__layer__shell__v1%20OVERLAY-5c6bc0.svg?style=for-the-badge&logo=wayland&logoColor=white)](#-arquitectura-dual)
[![Dual Engine](https://img.shields.io/badge/Engine-C11%20%2B%20Lua%205.3%20%2F%20GTK3-00599c.svg?style=for-the-badge&logo=c&logoColor=white)](#-arquitectura-dual)
[![Version](https://img.shields.io/badge/Release-v3.0.0-0ea5e9.svg?style=for-the-badge)](RELEASE_NOTES.md)

[![Model](https://img.shields.io/badge/Model-LiquidAI%20LFM3--1.7B--Q4__K__M-792ee5.svg?style=for-the-badge)](#-motor-de-inferencia-y-límites-de-cpu)
[![CPU Policy](https://img.shields.io/badge/CPU-Max%203%20Cores%20%7C%20nice%20--n%2015-2ea44f.svg?style=for-the-badge)](#-motor-de-inferencia-y-límites-de-cpu)
[![UI](https://img.shields.io/badge/UI-GTK3%20%2B%20Cairo%20Vector-e95420.svg?style=for-the-badge&logo=gnome&logoColor=white)](#-arquitectura-dual)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg?style=for-the-badge)](LICENSE)

<br/>

<p><em>Kitsu: Asistente animado transparente en capa <code>OVERLAY</code> con física de alzado al tocar o mantener presionado, cero indicadores de "Pensando...", interfaz gráfica sin emojis y consumo acotado a un máximo de 3 núcleos a prioridad <code>nice -n 15</code>.</em></p>

</div>

---

## ✨ Características Principales

| Módulo | Descripción | Tecnología |
| :--- | :--- | :--- |
| **Motor Nativo Wayland (v3.0)** | Binario C11 autónomo con `zwlr_layer_shell_v1` en capa `OVERLAY`, *click-through* real (`wl_surface_set_input_region`) y renderizador 2D ARGB8888. | C11 + Wayland + Lua 5.3 |
| **Suite Híbrida Lua/GTK3** | Panel de chat, ajustes en vivo, mini-reproductor MPRIS2, letras LRC sincronizadas, burbujas de telemetría, selector de temas y menú de texto. | Lua 5.3 + GTK3 + Cairo + C++17 |
| **Inferencia Local `LiquidAI/LFM3-1.7B`** | Servidor `llama.cpp` compilado con arquitectura `lfm3`, conectado en `127.0.0.1:9931`, tope estricto de **3 núcleos**, **`nice -n 15`** y razonamiento desactivado (`--reasoning off --reasoning-budget 0`). | `llama.cpp` (`bin/llama-server`) |
| **Física de Alzado y Estados PNG** | Al tocar o mantener presionado a Kitsu se **alza** (`dragged.png`), al soltar cae por gravedad (`falling.png`) y camina de regreso (`walking.png`). | `src/main.c`, `lib/widget.lua`, `assets/states/` |
| **Sensores Contextuales y RAG** | Detección de música (MPRIS2 vía `sd-bus`), ventana activa (COSMIC / ext-foreign-toplevel / wlr), navegador (`userscript/` PreMiD) y contexto LRCLIB / TVMaze / DuckDuckGo / Wikipedia. | `sd-bus` + `libcurl` + PreMiD HTTP |
| **Soporte Cloud Multi-Proveedor** | Conmutación opcional en la suite GTK a OpenAI, Google Gemini, Anthropic, OpenRouter o endpoint OpenAI compatible con llaves `0600`. | REST API + cURL |
| **Motor Modular de Temas y Agente** | Temas en caliente (`default`, `navi_lain`, `template`) y habilidades OpenClaw (bash, escritura, capturas, multimedia, búsqueda). | `themes/`, `lib/skills/` |

---

## 🏗️ Arquitectura Dual

Kitsu ofrece dos puntos de entrada que comparten el mismo servidor local `bin/llama-server` (`127.0.0.1:9931` con `models/LFM3-1.7B-Q4_K_M.gguf`) y la misma biblioteca de animaciones [`assets/states/`](assets/states/README.md):

```mermaid
flowchart TD
    subgraph Native_C11 ["Motor Wayland Nativo C11 (bin/kitsu-widget)"]
        WL["wayland_ui.c<br/>zwlr_layer_shell_v1 OVERLAY<br/>wl_surface_set_input_region"]
        R2D["render.c + png_loader.c<br/>Compositor 2D ARGB8888<br/>Fisica alzado/caida/caminata"]
        SNS["sensor_mpris.c (sd-bus)<br/>sensor_premid.c (:9932)<br/>Wayland foreign-toplevel"]
        BRAIN["lua/brain.lua<br/>Cerebro reactivo (SIGHUP reload)"]
        RAG["rag_llm.c<br/>LRCLIB / TVMaze / Wiki<br/>Auto-lanza llama-server"]
    end

    subgraph GTK_Suite ["Suite Hibrida Lua + GTK3 (lib/main.lua)"]
        W["lib/widget.lua + png_animator.lua"]
        LY["lib/wayland_layer.lua<br/>(lib/kitsu_layer_shell.so)"]
        CH["lib/chat.lua + player.lua + lyrics_bubble.lua"]
        AE["lib/ai_engine.lua + model_manager.lua"]
        SK["lib/openclaw_agent.lua + lib/skills/"]
    end

    subgraph Inference ["Motor de Inferencia Local y Cloud"]
        LS["bin/llama-server :9931<br/>nice -n 15 | -t 3 -tb 3<br/>--reasoning off --reasoning-budget 0"]
        M[("models/LFM3-1.7B-Q4_K_M.gguf<br/>(LiquidAI LFM3 1.7B Q4_K_M)")]
        CLOUD["Cloud REST API<br/>(OpenAI / Gemini / Anthropic / OpenRouter)"]
    end

    WL <--> R2D
    SNS --> BRAIN
    BRAIN <--> RAG
    RAG --> LS
    W <--> LY
    W --> CH
    CH --> AE
    SK --> AE
    AE --> LS
    AE --> CLOUD
    LS --> M
```

---

## 🧠 Motor de Inferencia y Límites de CPU

Ambos motores (C11 Wayland y Lua/GTK3) y el lanzador [`scripts/start_llama_liquid.sh`](scripts/start_llama_liquid.sh) aplican la misma política operativa:

- **Modelo:** `LiquidAI/LFM3-1.7B-GGUF` (`LFM3-1.7B-Q4_K_M.gguf`, ~1.1 GB, arquitectura tri-híbrida `lfm3`).
- **Endpoint local unificado:** `http://127.0.0.1:9931/v1/chat/completions`.
- **Máximo 3 núcleos de CPU:** `-t 3 -tb 3` (acotado entre `1` y `3` tanto en C, C++, Lua como Bash).
- **Baja prioridad del sistema:** lanzado con **`nice -n 15`** (`setpriority(PRIO_PROCESS, 0, 15)` en C/C++, `nice -n 15` en shell/GLib) y `PR_SET_PDEATHSIG` en `kitsu-widget` para evitar procesos huérfanos.
- **Sin "Pensando..." ni trazas de razonamiento:**
  - Se eliminaron todos los mensajes `"Pensando..."`, puntos animados y transiciones al estado `thinking`.
  - `llama-server` se ejecuta con `--reasoning off --reasoning-budget 0` para que `LFM3-1.7B` responda directamente en `message.content` sin consumir tokens ni latencia en bloques de razonamiento.

Para iniciar el servidor de IA de forma independiente o descargar el modelo manualmente:
```bash
./scripts/start_llama_liquid.sh --download   # Descarga LFM3-1.7B-Q4_K_M.gguf si falta
./scripts/start_llama_liquid.sh              # Inicia en 127.0.0.1:9931 (max 3 nucleos, nice 15)
```

---

## 🎭 Animaciones e Interacción Física

El modo predeterminado es **`assistant`** usando la colección de sprites transparentes de [`assets/states/`](assets/states/README.md).

### Interacción con el Personaje

| Acción | Motor Wayland C11 (`--wayland-beta`) | Suite Lua / GTK3 (`./run.sh`) |
| :--- | :--- | :--- |
| **Tocar / Mantener Clic Izquierdo** | Se **alza** de inmediato (`dragged.png`) con balanceo; permite arrastrar libremente. Al soltar ejecuta caída (`falling.png`) y caminata de regreso (`walking.png`). | Se **alza** de inmediato (`dragged.png`); en toque corto rota el estado de descanso y cae/camina de regreso; en **Doble Clic** abre el panel de Chat. |
| **Clic en la Burbuja** | Cierra la burbuja de diálogo actual. | Cierra la burbuja informativa / de letras. |
| **Clic Central** | Alterna entre modo `assistant` y `widget` (persiste en `config.json`). | Muestra u oculta el mini-reproductor MPRIS2. |
| **Clic Derecho / `Shift + Clic Der.`** | Oculta burbuja visible o alterna de modo. | Muestra datos en vivo (`Shift + Clic Der.` alterna modo `widget`/`assistant`). |
| **Señales en caliente (`kitsu-widget`)** | `kill -USR1 <pid>` cambia modo; `kill -HUP <pid>` recarga `lua/brain.lua` y PNGs. | — |

### Estados Activos (`assets/states/`)

| Estado | Archivos | Activación |
| :--- | :--- | :--- |
| `idle` (`idle_static`) | `4_static.png`, `4_1_static_blink.png` | Reposo con respiración y parpadeo natural |
| `music` | `1_music.png`, `1_1_music_blink.png`, `1_2_music_talking.png` | Música reproduciéndose (Spotify / YT Music / MPRIS2) |
| `video` | `2_video.png`, `2_1_video_blink.png`, `2_2_video_talking.png` | Video activo (`mpv`, `vlc`, `celluloid`, YouTube, Netflix, etc.) |
| `coding` | `7_coding.png`, `7_1_coding_blink.png`, `7_2_coding_talking.png` | Editor o IDE activo (`code`, `codium`, `nvim`, `zed`, etc.) |
| `music_coding` | `6_music_coding.png`, `6_1_music_coding_blink.png`, `6_2_music_coding_talking.png` | Música reproduciéndose + editor activo simultáneamente |
| `collab_*` | `5_1_collab_laptop.png`, `5_2_collab_phone.png`, `5_3_collab_book.png` | Rotación en reposo (y al tocar) o Google Colab |
| `dragged` | `dragged.png` | Al tocar, mantener presionado o arrastrar |
| `falling` | `falling.png` | Caída por gravedad al soltar |
| `walking` | `walking.png` | Caminata de regreso a la esquina |

---

## 🛠️ Instalación y Compilación Rápida

<details open>
<summary><b>Linux (Pop!_OS / Ubuntu / Debian / Arch)</b></summary>

### 1. Compilar el Motor Wayland C11 y el Puente `kitsu_layer_shell.so`

Requiere `gcc`, `make`, `curl` y encabezados de `wayland-client`, `libcurl`, `libsystemd` y `zlib` (si `pkg-config` no está instalado en el host, el `Makefile` utiliza automáticamente el sysroot local en `build/sysroot` si existe):

```bash
# Dependencias en Ubuntu / Debian / Pop!_OS:
sudo apt-get update && sudo apt-get install -y \
    build-essential gcc g++ make pkg-config curl git \
    libwayland-dev libwayland-bin libcurl4-gnutls-dev libsystemd-dev zlib1g-dev

# Compilar bin/kitsu-widget y lib/kitsu_layer_shell.so:
make all
```

### 2. Compilar `llama.cpp` (`bin/llama-server`) con Soporte `lfm3`

> **Importante:** Para ejecutar `LiquidAI/LFM3-1.7B` se requiere una versión reciente de `llama.cpp` con soporte para la arquitectura `lfm3`.

```bash
git clone --depth 1 https://github.com/ggml-org/llama.cpp.git build/llama.cpp
cmake -S build/llama.cpp -B build/llama.cpp-build \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
    -DLLAMA_BUILD_TESTS=OFF -DLLAMA_BUILD_EXAMPLES=OFF \
    -DLLAMA_BUILD_TOOLS=ON -DLLAMA_BUILD_SERVER=ON \
    -DLLAMA_BUILD_APP=OFF -DLLAMA_OPENSSL=OFF -DLLAMA_BUILD_UI=OFF \
    -DGGML_NATIVE=ON -DGGML_OPENMP=ON
cmake --build build/llama.cpp-build --target llama-server -j3
cp build/llama.cpp-build/bin/llama-server bin/llama-server
chmod 755 bin/llama-server
```

### 3. Descargar `LiquidAI/LFM3-1.7B` y Ejecutar

```bash
./scripts/start_llama_liquid.sh --download   # Solo descarga si no existe models/LFM3-1.7B-Q4_K_M.gguf

# Opción A: Motor nativo Wayland C11 (recomendado en Wayland / COSMIC / Sway / Hyprland)
./run.sh --wayland-beta

# Opción B: Suite completa Lua 5.3 + GTK3 (chat, letras LRC, mini-reproductor, skills)
./run.sh
```

### 4. Módulos C++ Opcionales para la Suite GTK3 (`qwen_native.so`)

Si deseas compilar la extensión C++17 (`lib/qwen_native.so`, `lib/libqwen_mmap_guard.so`, `bin/kitsu-bin`) para la suite GTK3:
```bash
sudo apt-get install -y \
    cmake libglib2.0-dev libx11-dev libxfixes-dev libxi-dev \
    lua5.3 liblua5.3-dev lua-lgi gir1.2-gtk-3.0 gir1.2-gdkpixbuf-2.0 gir1.2-pango-1.0

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j3
./install.sh
```

*(Opcional) Para generar paquetes `.deb` y `.tar.gz`:* `./scripts/build_packages.sh`

</details>

<details>
<summary><b>Windows (MSYS2 / MinGW-w64) y macOS</b></summary>

El soporte multiplataforma en `CMakeLists.txt` y `packaging/` empaqueta la suite Lua + C++17 para Windows (`packaging/windows/installer.nsi`) y macOS (`packaging/macos/build_dmg.sh`). Consulta [`packaging/README.md`](packaging/README.md) para más detalles.

</details>

---

## 💻 Comandos de Shell y Terminal

### Arranque y Modos de Ejecución
```bash
./run.sh --wayland-beta                 # Inicia motor nativo Wayland C11 en segundo plano
./run.sh --wayland-beta --mode widget   # Inicia en modo burbuja compacta
./run.sh                                # Inicia suite completa Lua 5.3 + GTK3
./run.sh --theme navi_lain              # Inicia suite GTK con tema Lain // NAVI
./run.sh --foreground                   # Ejecuta en primer plano con logs en consola
```

### Control de Energía, Procesos y Señales en Caliente
```bash
./bin/kitsu-power on                    # Enciende el widget
./bin/kitsu-power off                   # Detiene kitsu, kitsu-widget y llama-server
./bin/kitsu-power restart               # Reinicia el servicio activo

# Señales en vivo para bin/kitsu-widget:
kill -USR1 $(pgrep -x kitsu-widget)     # Alterna modo assistant <-> widget sin reiniciar
kill -HUP  $(pgrep -x kitsu-widget)     # Recarga lua/brain.lua y PNGs en caliente
```

### Diagnóstico de `llama-server` y Prueba de Inferencia
```bash
# Verificar servidor local, prioridad nice=15 y limite de 3 nucleos:
./scripts/start_llama_liquid.sh
curl -s http://127.0.0.1:9931/health
ps -o pid,ni,args -C llama-server

# Prueba directa de completado con LiquidAI/LFM3-1.7B:
curl -sS -X POST http://127.0.0.1:9931/v1/chat/completions \
  -H "Content-Type: application/json" \
  -d '{"messages":[{"role":"user","content":"Saluda en una frase corta en espanol."}],"max_tokens":40,"temperature":0.2}'
```

### Personalización de Avatar y Sprites
```bash
./bin/kitsu-avatar /ruta/a/tu_imagen.png   # Recorta 1:1 y aplica nuevo avatar
./bin/kitsu-avatar --reset                 # Restablece avatar por defecto
python3 scripts/generate_sprites.py        # Regenera sprites e iconos desde avatar_source.jpg
```

<details>
<summary><b>Atajos e integración en tu Shell favorito (Bash / Zsh / Fish)</b></summary>

Agrega estos alias apuntando a la ruta de tu repositorio (por ejemplo `~/Documents/kitsu-widget`):

**Bash (`~/.bashrc`) / Zsh (`~/.zshrc`):**
```bash
export KITSU_HOME="$HOME/Documents/kitsu-widget"
alias kitsu-beta="$KITSU_HOME/run.sh --wayland-beta"
alias kitsu-gtk="$KITSU_HOME/run.sh"
alias kitsu-llm="$KITSU_HOME/scripts/start_llama_liquid.sh"
alias kitsu-reload='kill -HUP $(pgrep -x kitsu-widget)'
alias kitsu-stop="$KITSU_HOME/bin/kitsu-power off"
```

**Fish (`~/.config/fish/config.fish`):**
```fish
set -gx KITSU_HOME "$HOME/Documents/kitsu-widget"
alias kitsu-beta "$KITSU_HOME/run.sh --wayland-beta"
alias kitsu-gtk  "$KITSU_HOME/run.sh"
alias kitsu-llm  "$KITSU_HOME/scripts/start_llama_liquid.sh"
alias kitsu-reload "kill -HUP (pgrep -x kitsu-widget)"
alias kitsu-stop "$KITSU_HOME/bin/kitsu-power off"
```

</details>

---

## ⚙️ Variables de Entorno

| Variable | Valor por Defecto | Descripción |
| :--- | :--- | :--- |
| `KITSU_MODE` | `assistant` | Modo inicial: `assistant` o `widget`. |
| `KITSU_STATES_DIR` | `assets/states` | Carpeta prioritaria de animaciones PNG. |
| `KITSU_ASSISTANT_DIR` | `assets/assistant` | Carpeta secundaria/legado de PNGs. |
| `KITSU_THEME` | `navi_lain` | Tema visual en la suite GTK (`default`, `navi_lain`, etc.). |
| `KITSU_LAYER` | `overlay` | Capa Wayland en `kitsu-widget` (`overlay` o `top`). |
| `KITSU_LLM_URL` | `http://127.0.0.1:9931/v1/chat/completions` | Endpoint de inferencia para `kitsu-widget`. |
| `KITSU_LLAMA_BIN` | `bin/llama-server` | Ruta al ejecutable `llama-server`. |
| `KITSU_LLAMA_MODEL` | `models/LFM3-1.7B-Q4_K_M.gguf` | Modelo GGUF a cargar. |
| `KITSU_LLAMA_THREADS` | `3` | Hilos CPU (acotados a máximo `3`). |
| `KITSU_LLAMA_CTX` | `2048` | Tamaño de contexto de `llama-server`. |
| `KITSU_NO_AUTO_LLAMA` | `0` | Si vale `1`, desactiva el arranque automático de `llama-server` en `kitsu-widget`. |
| `KITSU_PREMID_PORT` | `9932` | Puerto HTTP local para el userscript de navegador. |
| `KITSU_BRAIN_LUA` | `lua/brain.lua` | Ruta al script cerebro de `kitsu-widget`. |

---

## 📂 Mapa del Repositorio

Cada carpeta del proyecto cuenta con su propia guía técnica:

| Carpeta | Contenido | Documentación |
| :--- | :--- | :--- |
| `src/` | Código C11 del motor Wayland, puente `kitsu_layer_shell.c` y módulos C++17/C99 | [`src/README.md`](src/README.md) |
| `lua/` | Cerebro reactivo `brain.lua` del motor nativo C11 | [`lua/README.md`](lua/README.md) |
| `lib/` | Módulos Lua 5.3 + GTK3/Cairo de la suite completa | [`lib/README.md`](lib/README.md) |
| `lib/skills/` | Habilidades modulares del agente OpenClaw | [`lib/skills/README.md`](lib/skills/README.md) |
| `bin/` | Binarios compilados y lanzadores CLI (`kitsu`, `kitsu-widget`, `llama-server`, `kitsu-power`, `kitsu-avatar`) | [`bin/README.md`](bin/README.md) |
| `assets/` | Iconos vectoriales, sprites y animaciones PNG por estado | [`assets/README.md`](assets/README.md) |
| `assets/states/` | Colección completa de poses contextuales, parpadeo, habla y física | [`assets/states/README.md`](assets/states/README.md) |
| `assets/assistant/` | Pack ligero de respaldo para modo asistente | [`assets/assistant/README.md`](assets/assistant/README.md) |
| `models/` | Modelo `LFM3-1.7B-Q4_K_M.gguf` y `Modelfile` | [`models/README.md`](models/README.md) |
| `protocols/` | Especificaciones XML de protocolos Wayland / COSMIC | [`protocols/README.md`](protocols/README.md) |
| `scripts/` | Lanzador `llama-server`, generador de sprites y empaquetador `.deb` | [`scripts/README.md`](scripts/README.md) |
| `themes/` | Temas modulares (`default`, `navi_lain`, `template`) | [`themes/README.md`](themes/README.md) |
| `userscript/` | Puente navegador PreMiD (`kitsu-premid.user.js`) | [`userscript/README.md`](userscript/README.md) |
| `packaging/` | Recetas de empaquetado para Arch, macOS y Windows | [`packaging/README.md`](packaging/README.md) |

---

## 📚 Documentación Adicional

- [`agents.md`](agents.md): Guía técnica para agentes autónomos y desarrolladores core.
- [`CONTRIBUTING.md`](CONTRIBUTING.md): Estándares de código, dependencias, pruebas y flujo de Pull Requests.
- [`RELEASE_NOTES.md`](RELEASE_NOTES.md): Historial de versiones (`v3.0.0` y `v2.4.1`).
- [`DIAGNOSTICO.md`](DIAGNOSTICO.md): Auditoría técnica y estado de resolución de hallazgos.

---

## 📄 Licencia

Distribuido bajo la Licencia **MIT**. Consulta [`LICENSE`](LICENSE) para más información.

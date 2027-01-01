<div align="center">

# Kitsu v4 -- Desktop AI Companion & Media Suite

<img src="assets/banner.jpeg" alt="Kitsu Desktop AI Companion Avatar" width="800" style="border-radius: 10px; box-shadow: 0 10px 25px rgba(0,0,0,0.5);">

**Compañero de escritorio unificado y ultraligero compilado en Blood v0.0.29 con Wayland Layer-Shell + GTK3/Cairo, 20 estados Flow, altura coherente sentado/de pie, letras LRC sincronizadas, telemetría con comentarios reactivos de IA e inferencia local con `llama.cpp` + `LiquidAI/LFM3-1.7B`.**

[![OS Support](https://img.shields.io/badge/OS-Linux%20Wayland%2FX11%20%7C%20Cross--Platform-48b9c7.svg?style=for-the-badge&logo=linux&logoColor=white)](#instalacion-y-compilacion-rapida)
[![Wayland](https://img.shields.io/badge/Wayland-zwlr__layer__shell__v1%20OVERLAY-5c6bc0.svg?style=for-the-badge&logo=wayland&logoColor=white)](#arquitectura-unificada-blood-v0029)
[![Engine](https://img.shields.io/badge/Engine-Blood%20v0.0.29%20%2B%20C%20FFI-00599c.svg?style=for-the-badge)](#arquitectura-unificada-blood-v0029)
[![Version](https://img.shields.io/badge/Release-v4.0.0-0ea5e9.svg?style=for-the-badge)](RELEASE_NOTES.md)

[![Model](https://img.shields.io/badge/Model-LiquidAI%20LFM3--1.7B--Q4__K__M-792ee5.svg?style=for-the-badge)](#motor-de-inferencia-y-limites-de-cpu)
[![CPU Policy](https://img.shields.io/badge/CPU-Max%203%20Cores%20%7C%20nice%20--n%2015-2ea44f.svg?style=for-the-badge)](#motor-de-inferencia-y-limites-de-cpu)
[![States](https://img.shields.io/badge/Flow-20%20States%20%7C%20Coherent%20Height-e95420.svg?style=for-the-badge)](#estados-flow-y-altura-coherente)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg?style=for-the-badge)](LICENSE)

<br/>

<p><em>Kitsu v4: Motor nativo unificado en Blood v0.0.29 sobre capa <code>OVERLAY</code> con física de alzado, 20 estados Flow con línea base coherente, cero indicadores de "Pensando...", interfaz sin emojis y consumo acotado a un máximo de 3 núcleos a prioridad <code>nice -n 15</code>.</em></p>

</div>

---

## Caracteristicas Principales (v4.0.0)

| Módulo | Descripción | Tecnología |
| :--- | :--- | :--- |
| **Motor Unificado Blood v0.0.29** | Binario nativo único (`bin/kitsu`) compilado desde `workspace.blood` (`app/kitsu` + `pkg/kitsu_{core,assets,ai,sensors,skills,ui}`) con `clang`/`lld` y shims C FFI mínimos. | Blood v0.0.29 + Wayland + GTK3 |
| **20 Estados Flow y Altura Coherente** | 20 estados contextuales y expresivos normalizados en lienzos `512x512` sobre `y_floor = 476` (sentado `328px` vs de pie `420px`). | `assets/states/` + `kitsu sprites-process` |
| **Letras LRC Sincronizadas y Telemetría AI** | Reproductor MPRIS2 con letras `.lrc` en vivo (LRCLIB), cotizaciones (USD, EUR, BTC/ETH/SOL), clima y comentarios reactivos (`"11° afuera, deberias abrigarte!"`) con respaldo offline. | `sd-bus` + `libcurl` + LFM3-1.7B |
| **Inferencia Local `LiquidAI/LFM3-1.7B`** | Servidor `llama.cpp` en `127.0.0.1:9931`, tope estricto de **3 núcleos**, **`nice -n 15`** y razonamiento desactivado (`--reasoning off --reasoning-budget 0`). | `llama.cpp` (`bin/llama-server`) |
| **Física de Alzado e Interacción** | Al tocar o mantener presionado a Kitsu se **alza** (`dragged.png`), al soltar cae por gravedad (`falling.png`) y camina de regreso (`walking.png`). | `pkg/kitsu_ui` + `pkg/kitsu_assets` |
| **Seguridad Local-First** | Credenciales Cloud en `secrets.json` con permisos `0600`, enlace estricto a `127.0.0.1` y cero interpolación `bash -c`. | [SECURITY.md](SECURITY.md) |

---

## Arquitectura Unificada (Blood v0.0.29)

Kitsu v4 consolida el antiguo sistema dual C11 + Lua/GTK3 en un workspace Blood v0.0.29 (`workspace.blood`) organizado en 6 paquetes modulares (`pkg/kitsu_core`, `pkg/kitsu_assets`, `pkg/kitsu_ai`, `pkg/kitsu_sensors`, `pkg/kitsu_skills`, `pkg/kitsu_ui`) y el punto de entrada `app/kitsu`, conectado al mismo servidor `bin/llama-server` (`127.0.0.1:9931`):

```mermaid
flowchart TD
    subgraph Blood_Workspace ["Workspace Blood v0.0.29 (bin/kitsu)"]
        APP["app/kitsu<br/>CLI, Daemon & Subcomandos<br/>(sprites-process --verify)"]
        CORE["pkg/kitsu_core<br/>Config, Secrets 0600 & Event Loop"]
        UI["pkg/kitsu_ui<br/>zwlr_layer_shell_v1 OVERLAY + GTK3<br/>Coherent Height (y_floor=476)"]
        ASSETS["pkg/kitsu_assets<br/>20 Flow States + Fisica<br/>blink / talking overlays"]
        SNS["pkg/kitsu_sensors<br/>MPRIS2 (sd-bus), PreMiD (:9932)<br/>Letras LRC + Telemetria"]
        AI["pkg/kitsu_ai + pkg/kitsu_skills<br/>Comentario AI Reactivo & Skills"]
    end

    subgraph Inference ["Motor de Inferencia Local y Cloud"]
        LS["bin/llama-server 127.0.0.1:9931<br/>nice -n 15 | -t 3 -tb 3<br/>--reasoning off --reasoning-budget 0"]
        M[("models/LFM3-1.7B-Q4_K_M.gguf<br/>(LiquidAI LFM3 1.7B Q4_K_M)")]
        CLOUD["Cloud REST API (Opcional)<br/>secrets.json (0600)"]
    end

    APP --> CORE
    APP --> UI
    UI --> ASSETS
    SNS --> ASSETS
    SNS --> AI
    APP --> AI
    AI --> LS
    AI --> CLOUD
    LS --> M
```

---

## Motor de Inferencia y Limites de CPU

Kitsu aplica una política estricta de bajo impacto para no interferir con tu flujo de trabajo:

- **Modelo:** `LiquidAI/LFM3-1.7B-GGUF` (`LFM3-1.7B-Q4_K_M.gguf`, ~1.1 GB, arquitectura tri-híbrida `lfm3`).
- **Endpoint local unificado:** `http://127.0.0.1:9931/v1/chat/completions`.
- **Máximo 3 núcleos de CPU:** `-t 3 -tb 3` (acotado entre `1` y `3`).
- **Baja prioridad del sistema:** lanzado con **`nice -n 15`** (`setpriority(PRIO_PROCESS, 0, 15)`) y `PR_SET_PDEATHSIG` (`SIGTERM`) para evitar procesos huérfanos.
- **Sin "Pensando..." ni trazas de razonamiento:**
  - Cero textos `"Pensando..."`, puntos animados o estados de espera artificiales.
  - `llama-server` se ejecuta con `--reasoning off --reasoning-budget 0` para responder directamente en `message.content`.

Para iniciar el servidor de IA de forma independiente o descargar el modelo manualmente:
```bash
./scripts/start_llama_liquid.sh --download   # Descarga LFM3-1.7B-Q4_K_M.gguf si falta
./scripts/start_llama_liquid.sh              # Inicia en 127.0.0.1:9931 (max 3 nucleos, nice 15)
```

---

## Estados Flow y Altura Coherente

Todos los sprites de [`assets/states/`](assets/states/README.md) siguen una política estricta de **altura coherente** sobre lienzos `512x512` con línea de piso compartida (`y_floor = 476`):
- **Poses sentadas** (`328px` de altura efectiva) y **poses de pie** (`420px` de altura efectiva) mantienen proporciones consistentes sin saltos visuales al cambiar de estado.
- La integridad y proporciones se verifican automáticamente en CI y en local con:
  ```bash
  ./bin/kitsu sprites-process --verify assets/states
  ```

### Catalogo de los 20 Estados Flow

| Grupo | Estados | Activación / Uso |
| :--- | :--- | :--- |
| **Reposo y Contexto** | `idle`, `music`, `video`, `coding`, `music_coding` | Reposo, MPRIS2, reproductores de video, IDEs y programación con música |
| **Colaboración y Actividad** | `collab_laptop`, `collab_phone`, `collab_book`, `gaming`, `browsing`, `writing`, `terminal`, `coffee` | Rotación en descanso, estudio, juegos, navegación, escritura, terminal o pausa de café |
| **Física e Interacción** | `dragged`, `falling`, `walking` | Alzado al presionar, caída con gravedad y caminata de regreso (con variantes superpuestas `blink` y `talking`) |
| **Expresión y Telemetría** | `sleepy`, `happy`, `surprised`, `error` | Reacciones a clima, telemetría del sistema, alertas o estado de ánimo |

---

## Telemetria Reactiva y Letras LRC Sincronizadas

- **Letras LRC Sincronizadas:** Consulta automática en LRCLIB según la pista activa en MPRIS2 (`Spotify`, `YT Music`, `mpv`, etc.) mostrando la línea exacta en tiempo real.
- **Telemetría Multifuente:** Monitoreo periódico de clima local, tipo de cambio (`USD`, `EUR`), criptomonedas (`BTC`, `ETH`, `SOL`) y métricas del sistema (CPU/RAM).
- **Comentarios Reactivos de IA (con respaldo offline):** Kitsu interpreta la telemetría y genera observaciones naturales y breves (por ejemplo: `"11° afuera, deberias abrigarte!"`). Si `llama-server` no está activo, utiliza un motor de comentarios offline determinista con el mismo tono.

---

## Instalacion y Compilacion Rapida

### 1. Instalar Blood v0.0.29 y Dependencias del Sistema

```bash
# Dependencias en Ubuntu / Debian / Pop!_OS:
sudo apt-get update && sudo apt-get install -y \
    clang lld make pkg-config curl tar git \
    libwayland-bin libwayland-dev wayland-protocols \
    libgtk-3-dev libgtk-layer-shell-dev libsystemd-dev \
    libcurl4-openssl-dev zlib1g-dev

# Dependencias en Arch Linux:
sudo pacman -Syu --needed \
    clang lld make pkgconf curl git \
    wayland wayland-protocols gtk3 gtk-layer-shell systemd-libs zlib
```

Instala **Blood v0.0.29** en `~/.blood/bin` y añádelo a tu `PATH`:
```bash
mkdir -p ~/.blood/bin
curl -fsSL https://github.com/blood-lang/blood/releases/download/v0.0.29/blood-v0.0.29-linux-x86_64.tar.gz -o /tmp/blood.tar.gz
tar -xzf /tmp/blood.tar.gz -C ~/.blood --strip-components=1
export PATH="$HOME/.blood/bin:$PATH"
blood --version
```

### 2. Verificar, Probar y Compilar Kitsu v4

```bash
blood check
blood test
make all
./bin/kitsu sprites-process --verify assets/states
```

### 3. Descargar `LiquidAI/LFM3-1.7B` y Ejecutar

```bash
./scripts/start_llama_liquid.sh --download
./run.sh
```

Para habilitar el servicio de usuario `systemd`:
```bash
mkdir -p ~/.config/systemd/user
cp packaging/systemd/kitsu.service ~/.config/systemd/user/
systemctl --user daemon-reload && systemctl --user enable --now kitsu.service
```

---

## Comandos de Shell e Integracion

### Ejecucion y Control Rapido
```bash
./bin/kitsu                                  # Inicia Kitsu v4 en modo assistant
./bin/kitsu --mode widget                    # Inicia en modo burbuja compacta
./bin/kitsu sprites-process --verify assets/states  # Verifica los 20 estados y altura coherente
./bin/kitsu-power off                        # Detiene Kitsu y llama-server
```

### Shells integration

Agrega `~/.blood/bin` a tu `PATH` y configura los alias de Kitsu apuntando a tu repositorio (por defecto `~/Documents/kitsu-widget`):

#### Bash (`~/.bashrc`)
```bash
export PATH="$HOME/.blood/bin:$PATH"
export KITSU_HOME="$HOME/Documents/kitsu-widget"
alias kitsu="$KITSU_HOME/bin/kitsu"
alias kitsu-run="$KITSU_HOME/run.sh"
alias kitsu-llm="$KITSU_HOME/scripts/start_llama_liquid.sh"
alias kitsu-verify="$KITSU_HOME/bin/kitsu sprites-process --verify $KITSU_HOME/assets/states"
alias kitsu-stop="$KITSU_HOME/bin/kitsu-power off"
```

#### Zsh (`~/.zshrc`)
```zsh
export PATH="$HOME/.blood/bin:$PATH"
export KITSU_HOME="$HOME/Documents/kitsu-widget"
alias kitsu="$KITSU_HOME/bin/kitsu"
alias kitsu-run="$KITSU_HOME/run.sh"
alias kitsu-llm="$KITSU_HOME/scripts/start_llama_liquid.sh"
alias kitsu-verify="$KITSU_HOME/bin/kitsu sprites-process --verify $KITSU_HOME/assets/states"
alias kitsu-stop="$KITSU_HOME/bin/kitsu-power off"
```

#### Fish (`~/.config/fish/config.fish`)
```fish
fish_add_path "$HOME/.blood/bin"
set -gx KITSU_HOME "$HOME/Documents/kitsu-widget"
alias kitsu "$KITSU_HOME/bin/kitsu"
alias kitsu-run "$KITSU_HOME/run.sh"
alias kitsu-llm "$KITSU_HOME/scripts/start_llama_liquid.sh"
alias kitsu-verify "$KITSU_HOME/bin/kitsu sprites-process --verify $KITSU_HOME/assets/states"
alias kitsu-stop "$KITSU_HOME/bin/kitsu-power off"
```

#### Nushell (`~/.config/nushell/config.nu`)
```nu
$env.PATH = ($env.PATH | prepend ($env.HOME | path join ".blood" "bin") | uniq)
$env.KITSU_HOME = ($env.HOME | path join "Documents" "kitsu-widget")
def --wrapped kitsu [...args] { ^($env.KITSU_HOME | path join "bin" "kitsu") ...$args }
def --wrapped kitsu-run [...args] { ^($env.KITSU_HOME | path join "run.sh") ...$args }
def --wrapped kitsu-llm [...args] { ^($env.KITSU_HOME | path join "scripts" "start_llama_liquid.sh") ...$args }
def kitsu-verify [] { ^($env.KITSU_HOME | path join "bin" "kitsu") sprites-process --verify ($env.KITSU_HOME | path join "assets" "states") }
def kitsu-stop [] { ^($env.KITSU_HOME | path join "bin" "kitsu-power") off }
```

#### PowerShell (`$PROFILE`)
```powershell
$BloodBin = Join-Path $HOME ".blood\bin"
if ($env:PATH -notlike "*$BloodBin*") { $env:PATH = "$BloodBin$([IO.Path]::PathSeparator)$env:PATH" }
$env:KITSU_HOME = Join-Path $HOME "Documents\kitsu-widget"
function kitsu { & (Join-Path $env:KITSU_HOME "bin\kitsu") @args }
function kitsu-run { & (Join-Path $env:KITSU_HOME "run.sh") @args }
function kitsu-llm { & (Join-Path $env:KITSU_HOME "scripts\start_llama_liquid.sh") @args }
function kitsu-verify { & (Join-Path $env:KITSU_HOME "bin\kitsu") sprites-process --verify (Join-Path $env:KITSU_HOME "assets\states") }
function kitsu-stop { & (Join-Path $env:KITSU_HOME "bin\kitsu-power") off }
```

---

## Variables de Entorno

| Variable | Valor por Defecto | Descripción |
| :--- | :--- | :--- |
| `KITSU_MODE` | `assistant` | Modo inicial: `assistant` o `widget`. |
| `KITSU_STATES_DIR` | `assets/states` | Carpeta prioritaria de los 20 estados PNG. |
| `KITSU_THEME` | `navi_lain` | Tema visual (`default`, `navi_lain`, `template`). |
| `KITSU_LAYER` | `overlay` | Capa Wayland (`overlay` o `top`). |
| `KITSU_LLM_URL` | `http://127.0.0.1:9931/v1/chat/completions` | Endpoint de inferencia local. |
| `KITSU_LLAMA_BIN` | `bin/llama-server` | Ruta al ejecutable `llama-server`. |
| `KITSU_LLAMA_MODEL` | `models/LFM3-1.7B-Q4_K_M.gguf` | Modelo GGUF a cargar. |
| `KITSU_LLAMA_THREADS` | `3` | Hilos CPU (acotados a máximo `3`). |
| `KITSU_LLAMA_CTX` | `2048` | Tamaño de contexto de `llama-server`. |
| `KITSU_PREMID_PORT` | `9932` | Puerto HTTP local para el puente PreMiD. |

---

## Documentacion y Seguridad

- [`agents.md`](agents.md): Guía técnica para agentes autónomos y desarrolladores core.
- [`CONTRIBUTING.md`](CONTRIBUTING.md): Estándares de código, `blood check`/`blood test` y flujo de Pull Requests.
- [`RELEASE_NOTES.md`](RELEASE_NOTES.md): Notas de lanzamiento (`v4.0.0`, `v3.0.0`, `v2.4.1`).
- [`CHANGELOG.md`](CHANGELOG.md): Registro cronológico de cambios.
- [`SECURITY.md`](SECURITY.md): Política de seguridad (`0600` secrets, `127.0.0.1`, cero `bash -c`).
- [`packaging/README.md`](packaging/README.md): Empaquetado Arch, Debian, systemd y escritorio XDG.

---

## Licencia

Distribuido bajo la Licencia **MIT**. Consulta [`LICENSE`](LICENSE) para más información.

#!/usr/bin/env bash
# ======================================================================
#  run.sh  –  Lanza Kitsu v4.0.0 Desktop AI Suite (Binario Blood)
#
#  Uso:
#    ./run.sh                         (suite completa GTK3 + Wayland)
#    ./run.sh --mode widget           (burbuja compacta 112px)
#    ./run.sh --mode assistant        (personaje PNG transparente 512x512)
#    ./run.sh --theme navi_lain       (selecciona tema)
#    ./run.sh --foreground            (ejecuta en primer plano con logs)
#    ./run.sh --wayland-beta          (host nativo Wayland ARGB8888)
#    ./run.sh --install               (instala y compila dependencias)
# ======================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
INSTALL_DIR="${KITSU_INSTALL_DIR:-/opt/kitsu}"
export PATH="$HOME/.blood/bin:$HOME/.local/bin:$PATH"

stop_previous() {
    systemctl --user stop app-kitsu@autostart.service 2>/dev/null || true
    systemctl --user stop kitsu.service 2>/dev/null || true
    systemctl --user stop qwen-widget.service 2>/dev/null || true

    local KITSU_RUN_DIR="${XDG_RUNTIME_DIR:-${XDG_CACHE_HOME:-$HOME/.cache}}/kitsu"
    mkdir -p "$KITSU_RUN_DIR" && chmod 700 "$KITSU_RUN_DIR" 2>/dev/null || true
    for pf in "$KITSU_RUN_DIR/kitsu.pid" "$KITSU_RUN_DIR/kitsu-widget.pid" "$KITSU_RUN_DIR/kitsu-gtk.pid"; do
        if [ -f "$pf" ]; then
            local old_pid
            old_pid="$(cat "$pf" 2>/dev/null || true)"
            if [[ "$old_pid" =~ ^[0-9]+$ ]] && kill -0 "$old_pid" 2>/dev/null; then
                kill -CONT "$old_pid" 2>/dev/null || true
                kill -TERM "$old_pid" 2>/dev/null || true
            fi
            rm -f "$pf"
        fi
    done

    pkill -CONT -x kitsu-widget 2>/dev/null || true
    pkill -TERM -x kitsu-widget 2>/dev/null || true

    for _ in $(seq 1 20); do
        if ! pgrep -x kitsu-widget >/dev/null 2>&1; then
            break
        fi
        sleep 0.1
    done
}

resolve_binary() {
    local TARGET_DIR="$SCRIPT_DIR"
    if [ ! -x "${TARGET_DIR}/bin/kitsu" ] && [ -f "${TARGET_DIR}/Makefile" ]; then
        make -C "$TARGET_DIR" all >&2
    fi
    if [ -x "${TARGET_DIR}/bin/kitsu" ]; then
        echo "${TARGET_DIR}"
        return 0
    fi
    if [ -x "${INSTALL_DIR}/bin/kitsu" ]; then
        echo "${INSTALL_DIR}"
        return 0
    fi
    echo "  [FAIL] No se encontro binario ejecutable bin/kitsu. Ejecuta 'make all' primero." >&2
    exit 1
}

launch_kitsu() {
    local WAYLAND_ONLY="$1"
    shift

    local TARGET_DIR
    TARGET_DIR="$(resolve_binary)"

    local FOREGROUND=0
    local ARGS=()
    if [ "$WAYLAND_ONLY" -eq 1 ]; then
        ARGS+=("--wayland-beta")
    fi
    for arg in "$@"; do
        if [ "$arg" = "--foreground" ] || [ "$arg" = "-f" ]; then
            FOREGROUND=1
            ARGS+=("--foreground")
        else
            ARGS+=("$arg")
        fi
    done

    stop_previous

    export KITSU_DIR="$TARGET_DIR"
    export KITSU_ROOT="$TARGET_DIR"
    export LD_LIBRARY_PATH="${TARGET_DIR}/lib/native:${TARGET_DIR}/lib:/opt/kitsu/lib/native:/opt/kitsu/lib:$HOME/.local/lib:${LD_LIBRARY_PATH:-}"

    local EXEC_BIN="${TARGET_DIR}/bin/kitsu"
    if [ "$WAYLAND_ONLY" -eq 1 ] && [ -x "${TARGET_DIR}/bin/kitsu-widget" ]; then
        EXEC_BIN="${TARGET_DIR}/bin/kitsu-widget"
    fi

    if [ "$FOREGROUND" -eq 1 ]; then
        exec "$EXEC_BIN" "${ARGS[@]}"
    else
        local KITSU_LOG_DIR="${XDG_CACHE_HOME:-$HOME/.cache}/kitsu"
        local KITSU_RUN_DIR="${XDG_RUNTIME_DIR:-$KITSU_LOG_DIR}/kitsu"
        mkdir -p "$KITSU_LOG_DIR" "$KITSU_RUN_DIR" && chmod 700 "$KITSU_LOG_DIR" "$KITSU_RUN_DIR" 2>/dev/null || true
        local LOG_FILE="${KITSU_LOG_DIR}/kitsu.log"
        local PID_FILE="${KITSU_RUN_DIR}/kitsu.pid"
        if [ "$WAYLAND_ONLY" -eq 1 ]; then
            LOG_FILE="${KITSU_LOG_DIR}/kitsu-widget.log"
            PID_FILE="${KITSU_RUN_DIR}/kitsu-widget.pid"
        fi
        nohup "$EXEC_BIN" "${ARGS[@]}" >"$LOG_FILE" 2>&1 &
        local child_pid=$!
        echo "$child_pid" > "$PID_FILE"
        disown
        sleep 0.25
        if kill -0 "$child_pid" 2>/dev/null; then
            echo "  [OK] Kitsu v4.0.0 iniciado (PID: $child_pid, log: $LOG_FILE)"
        else
            rm -f "$PID_FILE"
            echo "  [FAIL] Kitsu termino prematuramente. Ultimas lineas del log ($LOG_FILE):" >&2
            tail -n 20 "$LOG_FILE" >&2 || true
            exit 1
        fi
    fi
}

case "${1:-}" in
    --wayland-beta)
        shift
        launch_kitsu 1 "$@"
        ;;
    --install)
        "${SCRIPT_DIR}/install.sh"
        ;;
    --run)
        shift
        launch_kitsu 0 "$@"
        ;;
    *)
        launch_kitsu 0 "$@"
        ;;
esac

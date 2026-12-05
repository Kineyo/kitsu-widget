#!/usr/bin/env bash
# ======================================================================
#  run.sh  –  Lanza Kitsu Desktop AI Suite (unificado en lib/main.lua)
#
#  Uso:
#    ./run.sh                         (modo guardado: widget o assistant)
#    ./run.sh --mode widget           (burbuja compacta 72px)
#    ./run.sh --mode assistant        (personaje PNG transparente animado)
#    ./run.sh --foreground            (ejecuta en primer plano con logs)
#    ./run.sh --install               (instala y compila dependencias)
#    ./run.sh --wayland-beta          (prototipo experimental C11 Wayland)
# ======================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
INSTALL_DIR="${KITSU_INSTALL_DIR:-/opt/kitsu}"
export PATH="$HOME/.local/bin:$PATH"

stop_previous() {
    # Detener servicios systemd y variantes previas (evita conflictos en puerto 9932)
    systemctl --user stop app-kitsu@autostart.service 2>/dev/null || true
    systemctl --user stop kitsu.service 2>/dev/null || true
    systemctl --user stop qwen-widget.service 2>/dev/null || true

    KITSU_RUN_DIR="${XDG_RUNTIME_DIR:-${XDG_CACHE_HOME:-$HOME/.cache}}/kitsu"
    mkdir -p "$KITSU_RUN_DIR" && chmod 700 "$KITSU_RUN_DIR" 2>/dev/null || true
    for pf in "$KITSU_RUN_DIR/kitsu-widget.pid" "$KITSU_RUN_DIR/kitsu-gtk.pid"; do
        if [ -f "$pf" ]; then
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

run_suite() {
    local TARGET_DIR="$SCRIPT_DIR"
    if [ ! -f "${TARGET_DIR}/lib/main.lua" ] && [ -d "$INSTALL_DIR" ]; then
        TARGET_DIR="$INSTALL_DIR"
    fi

    local FOREGROUND=0
    local ARGS=()
    for arg in "$@"; do
        if [ "$arg" = "--foreground" ] || [ "$arg" = "-f" ]; then
            FOREGROUND=1
        else
            ARGS+=("$arg")
        fi
    done

    stop_previous

    if [ ! -f "${TARGET_DIR}/lib/kitsu_layer_shell.so" ] && [ -f "${TARGET_DIR}/Makefile" ]; then
        make -C "$TARGET_DIR" lib/kitsu_layer_shell.so >/dev/null 2>&1 || true
    fi

    export KITSU_DIR="$TARGET_DIR"
    export KITSU_ROOT="$TARGET_DIR"
    export QWEN_WIDGET_DIR="$TARGET_DIR"
    export QWEN_WIDGET_ROOT="$TARGET_DIR"
    if [ -n "${WAYLAND_DISPLAY:-}" ] && [ -f "${TARGET_DIR}/lib/kitsu_layer_shell.so" ]; then
        export GDK_BACKEND=wayland
    else
        export GDK_BACKEND=x11
    fi
    export LD_LIBRARY_PATH="${TARGET_DIR}/lib/native:${TARGET_DIR}/lib:/opt/kitsu/lib/native:/opt/kitsu/lib:$HOME/.local/lib:${LD_LIBRARY_PATH:-}"

    local EXEC_BIN="${TARGET_DIR}/bin/kitsu"
    if [ ! -x "$EXEC_BIN" ]; then
        EXEC_BIN="${TARGET_DIR}/bin/qwen-widget"
    fi

    if [ "$FOREGROUND" -eq 1 ]; then
        exec "$EXEC_BIN" "${ARGS[@]}"
    else
        local KITSU_LOG_DIR="${XDG_CACHE_HOME:-$HOME/.cache}/kitsu"
        local KITSU_RUN_DIR="${XDG_RUNTIME_DIR:-$KITSU_LOG_DIR}/kitsu"
        mkdir -p "$KITSU_LOG_DIR" "$KITSU_RUN_DIR" && chmod 700 "$KITSU_LOG_DIR" "$KITSU_RUN_DIR" 2>/dev/null || true
        nohup "$EXEC_BIN" "${ARGS[@]}" >"${KITSU_LOG_DIR}/kitsu.log" 2>&1 &
        echo $! > "${KITSU_RUN_DIR}/kitsu-gtk.pid"
        disown
        echo "  [OK] Kitsu Desktop AI iniciado (PID: $!, log: ${KITSU_LOG_DIR}/kitsu.log)"
    fi
}

run_wayland_beta() {
    local FOREGROUND=0
    local ARGS=()
    for arg in "$@"; do
        if [ "$arg" = "--foreground" ] || [ "$arg" = "-f" ]; then
            FOREGROUND=1
        else
            ARGS+=("$arg")
        fi
    done

    if [ -f "${SCRIPT_DIR}/Makefile" ]; then
        make -C "$SCRIPT_DIR" bin/kitsu-widget
    fi
    if [ ! -x "${SCRIPT_DIR}/bin/kitsu-widget" ]; then
        echo "  [FAIL] No se encontro ejecutable ${SCRIPT_DIR}/bin/kitsu-widget" >&2
        exit 1
    fi

    stop_previous
    export KITSU_DIR="$SCRIPT_DIR"
    export KITSU_ROOT="$SCRIPT_DIR"
    export LD_LIBRARY_PATH="${SCRIPT_DIR}/lib/native:${SCRIPT_DIR}/lib:/opt/kitsu/lib/native:/opt/kitsu/lib:$HOME/.local/lib:${LD_LIBRARY_PATH:-}"

    if [ "$FOREGROUND" -eq 1 ]; then
        exec "${SCRIPT_DIR}/bin/kitsu-widget" "${ARGS[@]}"
    else
        local KITSU_LOG_DIR="${XDG_CACHE_HOME:-$HOME/.cache}/kitsu"
        local KITSU_RUN_DIR="${XDG_RUNTIME_DIR:-$KITSU_LOG_DIR}/kitsu"
        mkdir -p "$KITSU_LOG_DIR" "$KITSU_RUN_DIR" && chmod 700 "$KITSU_LOG_DIR" "$KITSU_RUN_DIR" 2>/dev/null || true
        local LOG_FILE="${KITSU_LOG_DIR}/kitsu-widget.log"
        nohup "${SCRIPT_DIR}/bin/kitsu-widget" "${ARGS[@]}" >"$LOG_FILE" 2>&1 &
        local child_pid=$!
        echo "$child_pid" > "${KITSU_RUN_DIR}/kitsu-widget.pid"
        disown
        sleep 0.3
        if kill -0 "$child_pid" 2>/dev/null; then
            echo "  [OK] kitsu-widget (Wayland) iniciado (PID: $child_pid, log: $LOG_FILE)"
        else
            rm -f "${KITSU_RUN_DIR}/kitsu-widget.pid"
            echo "  [FAIL] kitsu-widget termino prematuramente. Ultimas lineas del log ($LOG_FILE):" >&2
            tail -n 20 "$LOG_FILE" >&2 || true
            exit 1
        fi
    fi
}

case "${1:-}" in
    --wayland-beta)
        shift
        run_wayland_beta "$@"
        ;;
    --install)
        "${SCRIPT_DIR}/install.sh"
        ;;
    --run)
        shift
        run_suite "$@"
        ;;
    *)
        run_suite "$@"
        ;;
esac

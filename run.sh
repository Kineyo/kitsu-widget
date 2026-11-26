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
    # Cerrar ambas variantes si quedaron corriendo o suspendidas
    pkill -CONT -x kitsu-widget 2>/dev/null || true
    pkill -TERM -x kitsu-widget 2>/dev/null || true
    pkill -f "lua.*main.lua" 2>/dev/null || true
    sleep 0.25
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
        nohup "$EXEC_BIN" "${ARGS[@]}" >/tmp/kitsu.log 2>&1 &
        disown
        echo "  [OK] Kitsu Desktop AI iniciado (PID: $!, log: /tmp/kitsu.log)"
    fi
}

run_wayland_beta() {
    if [ ! -x "${SCRIPT_DIR}/bin/kitsu-widget" ]; then
        make -C "$SCRIPT_DIR"
    fi
    stop_previous
    export KITSU_DIR="$SCRIPT_DIR"
    nohup "${SCRIPT_DIR}/bin/kitsu-widget" "$@" >/tmp/kitsu-widget.log 2>&1 &
    disown
    echo "  [OK] kitsu-widget (beta) iniciado (PID: $!, log: /tmp/kitsu-widget.log)"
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

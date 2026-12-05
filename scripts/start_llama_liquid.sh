#!/usr/bin/env bash
# ==============================================================================
#  scripts/start_llama_liquid.sh
#  Levanta llama-server local optimizado para CPU con Liquid AI (LFM3-1.7B)
#  en http://127.0.0.1:9931 (maximo 3 nucleos y prioridad nice -n 15).
#
#  Uso:
#    ./scripts/start_llama_liquid.sh [ruta_al_modelo.gguf]
#    ./scripts/start_llama_liquid.sh --download   # descarga LFM3-1.7B Q4_K_M
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PORT="${KITSU_LLAMA_PORT:-9931}"
HOST="${KITSU_LLAMA_HOST:-127.0.0.1}"
CTX="${KITSU_LLAMA_CTX:-2048}"
NICE_LEVEL="${KITSU_LLAMA_NICE:-15}"

THREADS="${KITSU_LLAMA_THREADS:-3}"
if ! [[ "$THREADS" =~ ^[0-9]+$ ]]; then
    THREADS=3
fi
if [ "$THREADS" -gt 3 ]; then THREADS=3; fi
if [ "$THREADS" -lt 1 ]; then THREADS=1; fi

verify_gguf() {
    local f="$1"
    [ -f "$f" ] || return 1
    local sz
    sz="$(stat -c%s "$f" 2>/dev/null || echo 0)"
    [ "$sz" -ge 10485760 ] || return 1
    local magic
    magic="$(head -c 4 "$f" 2>/dev/null | tr -d '\0')"
    [ "$magic" = "GGUF" ] || return 1
    return 0
}

# 1. Localizar llama-server y librerías compartidas
LLAMA_BIN=""
for cand in "${KITSU_LLAMA_BIN:-}" "${SCRIPT_DIR}/bin/llama-server" "/opt/kitsu/bin/llama-server" "$(command -v llama-server 2>/dev/null || true)"; do
    if [ -n "$cand" ] && [ -x "$cand" ]; then
        LLAMA_BIN="$cand"
        break
    fi
done

if [ -z "$LLAMA_BIN" ]; then
    echo "[liquid-ai] ERROR: llama-server no encontrado." >&2
    exit 1
fi

export LD_LIBRARY_PATH="${SCRIPT_DIR}/lib/native:/opt/kitsu/lib/native:${LD_LIBRARY_PATH:-}"

# 2. Descarga opcional de Liquid AI LFM3-1.7B-Q4_K_M
MODEL_DIR="${SCRIPT_DIR}/models"
USER_MODEL_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/kitsu/models"
DEFAULT_LFM_URL="https://huggingface.co/LiquidAI/LFM3-1.7B-GGUF/resolve/main/LFM3-1.7B-Q4_K_M.gguf"
DEFAULT_LFM_PATH="${MODEL_DIR}/LFM3-1.7B-Q4_K_M.gguf"

if [ "${1:-}" = "--download" ]; then
    mkdir -p "$MODEL_DIR"
    echo "[liquid-ai] Descargando LFM3-1.7B-Q4_K_M.gguf..."
    if ! curl -fSL --retry 3 --retry-delay 2 --progress-bar "$DEFAULT_LFM_URL" -o "${DEFAULT_LFM_PATH}.part"; then
        rm -f "${DEFAULT_LFM_PATH}.part"
        echo "[liquid-ai] ERROR: Falló la descarga HTTP del modelo." >&2
        exit 1
    fi
    if ! verify_gguf "${DEFAULT_LFM_PATH}.part"; then
        rm -f "${DEFAULT_LFM_PATH}.part"
        echo "[liquid-ai] ERROR: Archivo descargado inválido (no es un GGUF >= 10 MB)." >&2
        exit 1
    fi
    mv "${DEFAULT_LFM_PATH}.part" "$DEFAULT_LFM_PATH"
    shift
fi

# 3. Resolver ruta del modelo GGUF
MODEL_PATH="${1:-${KITSU_LLAMA_MODEL:-}}"
if [ -z "$MODEL_PATH" ]; then
    for cand in \
        "${MODEL_DIR}/LFM3-1.7B-Q4_K_M.gguf" \
        "/opt/kitsu/models/LFM3-1.7B-Q4_K_M.gguf" \
        "${USER_MODEL_DIR}/LFM3-1.7B-Q4_K_M.gguf" \
        "${MODEL_DIR}/LFM2.5-1.2B-Instruct-Q4_K_M.gguf" \
        "/opt/kitsu/models/LFM2.5-1.2B-Instruct-Q4_K_M.gguf" \
        "${USER_MODEL_DIR}/LFM2.5-1.2B-Instruct-Q4_K_M.gguf" \
        "${MODEL_DIR}/LFM2-700M-Q4_K_M.gguf" \
        "/opt/kitsu/models/LFM2-700M-Q4_K_M.gguf" \
        "${USER_MODEL_DIR}/LFM2-700M-Q4_K_M.gguf"; do
        if verify_gguf "$cand"; then
            MODEL_PATH="$cand"
            break
        fi
    done
fi

if [ -z "$MODEL_PATH" ] || ! verify_gguf "$MODEL_PATH"; then
    echo "[liquid-ai] ERROR: No se encontró un modelo Liquid AI GGUF válido (>= 10 MB)." >&2
    echo "  Descárgalo con: $0 --download" >&2
    echo "  O pasa la ruta: $0 /ruta/LFM3-1.7B-Q4_K_M.gguf" >&2
    exit 1
fi

echo "[liquid-ai] Iniciando llama-server en http://${HOST}:${PORT}"
echo "[liquid-ai] Modelo: ${MODEL_PATH} | ctx=${CTX} | threads=${THREADS} (max 3) | nice=${NICE_LEVEL} | prompt-caching activo"

exec nice -n "$NICE_LEVEL" "$LLAMA_BIN" \
    -m "$MODEL_PATH" \
    --host "$HOST" \
    --port "$PORT" \
    -c "$CTX" \
    -t "$THREADS" \
    -tb "$THREADS" \
    -b 256 \
    -ub 128 \
    -np 1 \
    --reasoning off \
    --reasoning-budget 0 \
    --no-reasoning-preserve \
    --no-warmup

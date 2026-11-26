#!/usr/bin/env bash
# ==============================================================================
#  scripts/start_llama_liquid.sh
#  Levanta llama-server local optimizado para CPU con Liquid AI (LFM2.5 / LFM2)
#  en http://127.0.0.1:9931 (< 4s de inferencia, baja huella de RAM).
#
#  Uso:
#    ./scripts/start_llama_liquid.sh [ruta_al_modelo.gguf]
#    ./scripts/start_llama_liquid.sh --download   # descarga LFM2.5-1.2B Q4_K_M
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PORT="${KITSU_LLAMA_PORT:-9931}"
HOST="${KITSU_LLAMA_HOST:-127.0.0.1}"
CTX="${KITSU_LLAMA_CTX:-1024}"

NPROC="$(nproc 2>/dev/null || echo 4)"
THREADS="${KITSU_LLAMA_THREADS:-$(( NPROC > 6 ? 6 : NPROC ))}"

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

# 2. Descarga opcional de Liquid AI LFM2.5-1.2B-Instruct-Q4_K_M
MODEL_DIR="${SCRIPT_DIR}/models"
DEFAULT_LFM_URL="https://huggingface.co/LiquidAI/LFM2.5-1.2B-Instruct-GGUF/resolve/main/LFM2.5-1.2B-Instruct-Q4_K_M.gguf"
DEFAULT_LFM_PATH="${MODEL_DIR}/LFM2.5-1.2B-Instruct-Q4_K_M.gguf"

if [ "${1:-}" = "--download" ]; then
    mkdir -p "$MODEL_DIR"
    echo "[liquid-ai] Descargando LFM2.5-1.2B-Instruct-Q4_K_M.gguf..."
    curl -L --progress-bar "$DEFAULT_LFM_URL" -o "${DEFAULT_LFM_PATH}.part"
    mv "${DEFAULT_LFM_PATH}.part" "$DEFAULT_LFM_PATH"
    shift
fi

# 3. Resolver ruta del modelo GGUF
MODEL_PATH="${1:-${KITSU_LLAMA_MODEL:-}}"
if [ -z "$MODEL_PATH" ]; then
    for cand in \
        "${MODEL_DIR}/LFM2.5-1.2B-Instruct-Q4_K_M.gguf" \
        "${MODEL_DIR}/LFM2-700M-Q4_K_M.gguf" \
        "/opt/kitsu/models/LFM2.5-1.2B-Instruct-Q4_K_M.gguf" \
        "/opt/kitsu/models/LFM2-700M-Q4_K_M.gguf"; do
        if [ -f "$cand" ]; then
            MODEL_PATH="$cand"
            break
        fi
    done
fi

if [ -z "$MODEL_PATH" ] || [ ! -f "$MODEL_PATH" ]; then
    echo "[liquid-ai] ERROR: No se encontró modelo Liquid AI GGUF." >&2
    echo "  Descárgalo con: $0 --download" >&2
    echo "  O pasa la ruta: $0 /ruta/LFM2.5-1.2B-Instruct-Q4_K_M.gguf" >&2
    exit 1
fi

echo "[liquid-ai] Iniciando llama-server en http://${HOST}:${PORT}"
echo "[liquid-ai] Modelo: ${MODEL_PATH} | ctx=${CTX} | threads=${THREADS} | prompt-caching activo (cache_prompt:true)"

exec "$LLAMA_BIN" \
    -m "$MODEL_PATH" \
    --host "$HOST" \
    --port "$PORT" \
    -c "$CTX" \
    -t "$THREADS" \
    -tb "$THREADS" \
    -b 256 \
    -ub 128 \
    -np 1 \
    --no-warmup

# Modelos Locales GGUF (`models/`)

Almacena los pesos cuantizados para inferencia local con [`../bin/llama-server`](../bin/README.md) y la especificación de parámetros [`Modelfile`](Modelfile).

---

## Modelo Predeterminado

| Propiedad | Valor |
| :--- | :--- |
| **Repositorio** | `LiquidAI/LFM3-1.7B-GGUF` |
| **Archivo esperado** | `models/LFM3-1.7B-Q4_K_M.gguf` (~1.1 GB, arquitectura `lfm3`) |
| **Endpoint local** | `http://127.0.0.1:9931/v1/chat/completions` |
| **Límites de ejecución** | Máximo **3 núcleos** (`-t 3 -tb 3`), prioridad **`nice -n 15`**, contexto `2048` |
| **Modo sin razonamiento** | `--reasoning off --reasoning-budget 0` (sin trazas de "pensando") |
| **Control en Git** | Los archivos `*.gguf` están ignorados en `.gitignore`. |

## Descarga e Integridad

- **Con el script del proyecto:**
  ```bash
  ./scripts/start_llama_liquid.sh --download
  ```
- **Descarga manual directa:**
  ```bash
  curl -L "https://huggingface.co/LiquidAI/LFM3-1.7B-GGUF/resolve/main/LFM3-1.7B-Q4_K_M.gguf" \
       -o models/LFM3-1.7B-Q4_K_M.gguf.part && \
  mv models/LFM3-1.7B-Q4_K_M.gguf.part models/LFM3-1.7B-Q4_K_M.gguf
  ```
- En la suite Lua/GTK3, [`../lib/model_manager.lua`](../lib/model_manager.lua) verifica la cabecera mágica `GGUF` antes de iniciar el servidor.
- [`Modelfile`](Modelfile) mantiene parámetros equivalentes (`num_thread 3`, `num_ctx 2048`, `temperature 0.2`, `top_k 50`, `repeat_penalty 1.1`) para entornos compatibles.

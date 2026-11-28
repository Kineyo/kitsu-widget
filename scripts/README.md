# Scripts de Operación, Assets y Empaquetado (`scripts/`)

Contiene los scripts auxiliares para lanzar el servidor local de IA, regenerar sprites y construir paquetes distribuibles.

---

## Scripts Disponibles

| Script | Propósito | Uso típico |
| :--- | :--- | :--- |
| `start_llama_liquid.sh` | Descarga opcionalmente `LFM3-1.7B-Q4_K_M.gguf` y levanta `bin/llama-server` en `127.0.0.1:9931` limitado a máximo **3 núcleos**, **`nice -n 15`** y `--reasoning off --reasoning-budget 0`. | `./scripts/start_llama_liquid.sh` o `./scripts/start_llama_liquid.sh --download` |
| `generate_sprites.py` | Procesa `assets/avatar_source.jpg` (elimina EXIF, recorta, aplica halos por estado y supersampling) para regenerar `assets/sprites/*.png`, `*.webp` e `assets/icons/*.png`. | `python3 scripts/generate_sprites.py` |
| `build_packages.sh` | Compila con CMake y empaqueta `.deb` (`amd64`) y `.tar.gz` en `dist/`. | `./scripts/build_packages.sh` |

## Variables de Entorno de `start_llama_liquid.sh`

- `KITSU_LLAMA_PORT` (defecto `9931`)
- `KITSU_LLAMA_HOST` (defecto `127.0.0.1`)
- `KITSU_LLAMA_CTX` (defecto `2048`)
- `KITSU_LLAMA_THREADS` (defecto `3`, acotado `1..3`)
- `KITSU_LLAMA_NICE` (defecto `15`)
- `KITSU_LLAMA_BIN` / `KITSU_LLAMA_MODEL` (rutas manuales opcionales)

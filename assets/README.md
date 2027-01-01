# Recursos Gráficos y Animaciones (`assets/`)

Almacena los iconos vectoriales, avatares base, sprites del modo compacto y secuencias PNG transparentes del modo asistente.

---

## Estructura del Directorio

| Ruta | Uso | Documentación |
| :--- | :--- | :--- |
| `states/` | Colección principal de 20 estados PNG recortados transparentes + `anim.json` (escala relativa a pantalla) para modo `assistant`: estados contextuales (`music`, `video`, `coding`, `music_coding`, `collab_*`, `gaming`, `browsing`, `writing`, `terminal`, `sleepy`, `happy`, `surprised`, `error`, `coffee`), parpadeos (`*_blink`), habla (`*_talking`) y física (`dragged`, `falling`, `walking`). | [`states/README.md`](states/README.md) |
| `sprites/` | Sprites recortados de estados en formato `.png` y `.webp` para la burbuja compacta (`mode = widget`). | — |
| `icons/` | Iconos monocromos de interfaz (chat, ajustes, reproducción, pausa, volumen, pin, cerrar, etc.). | — |
| `avatar_source.jpg`, `avatar.jpg`, `avatar.png`, `icon.png` | Arte maestro y avatares circulares procesados sin metadatos EXIF. | — |

## Orden de Prioridad de Carga (Modo Asistente)

1. `KITSU_STATES_DIR` o `KITSU_ASSISTANT_DIR` (o `--assistant-dir`).
2. `assistant_dir` guardado en configuración del usuario.
3. `assets/states/` (carpeta prioritaria del proyecto).
4. `~/.config/kitsu/states/` / `~/.config/kitsu-widget/assistant/`.
5. Sprites del tema activo como fallback.

## Regenerar Sprites

Procesa y verifica sprites con el binario nativo Blood:
```bash
./bin/kitsu sprites-process --verify assets/states
```

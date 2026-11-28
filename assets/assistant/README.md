# Pack Ligero de Animaciones PNG para Modo Asistente (Kitsu)

Este directorio actúa como pack de respaldo ligero cuando Kitsu opera en **modo Asistente PNG** (`assistant`). Para la colección completa de estados contextuales, parpadeos, poses de habla y física (alzado, caída y caminata), consulta [`../states/README.md`](../states/README.md).

## Rutas de Carga (Orden de Prioridad)

1. Variable de entorno `KITSU_STATES_DIR` o `KITSU_ASSISTANT_DIR` (o flag CLI `--assistant-dir <ruta>`).
2. Carpeta elegida en Ajustes (`"assistant_dir"` en `~/.config/kitsu/config.json` o `~/.config/kitsu-widget/config.json`).
3. `assets/states/` dentro del repositorio o `/opt/kitsu/assets/states/`.
4. `~/.config/kitsu/states/` o `~/.config/kitsu/assistant/`.
5. `assets/assistant/` (este directorio) como respaldo base.

Si falta algún estado, Kitsu recurre a los sprites transparentes del tema activo (`themes/<tema>/assets/sprites/` o `assets/sprites/`).

## Convenciones de Nombres de PNGs

Cada estado (`idle`, `music`, `talking` [alias `chatting`], `video`, `coding`, `music_coding`, `collab_laptop`, `collab_phone`, `collab_book`, `dragged`, `falling`, `walking`) soporta tres formatos:

1. **Secuencia numerada de frames** (hasta 16 frames por estado):
   - `<estado>_0.png`, `<estado>_1.png`, ... (o `<estado>_1.png`, `<estado>_2.png`, ...)
   - O en subcarpetas: `<estado>/0.png`, `<estado>/1.png`, ...
2. **Spritesheet horizontal**:
   - `<estado>_sheet.png` o `<estado>_strip.png`
3. **PNG estático por estado**:
   - `<estado>.png`

> **Nota sobre estado `thinking`:** Por política del proyecto se eliminaron los mensajes `"Pensando..."` y el estado visual de pensamiento (`thinking.png` solo se conserva en esta carpeta por compatibilidad histórica y no se activa durante la inferencia).

### Parpadeo Opcional (`idle`)
- `idle_blink.png` o `blink.png`: parpadea brevemente cada ~3.6 segundos mientras está en reposo.

### Metadatos Opcionales (`anim.json`)
```json
{
  "fps": 24,
  "idle_static_ms": 400,
  "music_ms": 200,
  "talking_ms": 140
}
```

## Cómo Alternar Entre Modo Widget y Asistente PNG

- **En `kitsu-widget` (motor Wayland C11):** Clic central sobre el personaje o `kill -USR1 <pid>`.
- **En la suite Lua/GTK3:** **`Shift + Clic derecho`** sobre Kitsu, o desde **Ajustes -> General -> Modo de Visualización**.
- **Desde terminal:**
  ```bash
  ./run.sh --wayland-beta --mode assistant
  ./run.sh --mode widget
  ```

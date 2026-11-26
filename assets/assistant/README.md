# Pack de Animaciones PNG para Modo Asistente (Kitsu)

Este directorio permite personalizar el personaje transparente animado usado cuando Kitsu opera en **modo Asistente PNG** (`assistant`), manteniendo todas las funciones del widget (letras LRC sincronizadas, burbujas de cripto/clima/canción, mini-reproductor y chat IA).

## Rutas de Carga (Orden de Prioridad)

1. Variable de entorno `KITSU_ASSISTANT_DIR` o flag CLI `--assistant-dir <ruta>`.
2. Carpeta elegida desde **Ajustes -> 1. General -> Carpeta PNGs...** (`"assistant_dir"` en `~/.config/kitsu/config.json`).
3. `~/.config/kitsu/assistant/` (o `$XDG_CONFIG_HOME/kitsu/assistant/`).
4. `~/.config/kitsu-widget/assistant/`.
5. `assets/assistant/` dentro del repositorio o `/opt/kitsu/assets/assistant/`.

Si un estado no tiene archivos personalizados en el directorio prioritario, Kitsu hace fallback automático a los sprites transparentes del tema activo (`themes/<tema>/assets/sprites/` o `assets/sprites/`).

## Convenciones de Nombres de PNGs

Cada estado (`idle`, `hover`, `chatting` [alias `talking`], `thinking`, `music`, `grammar`, `error`) soporta tres formatos:

1. **Secuencia numerada de frames** (hasta 16 frames por estado):
   - `<estado>_0.png`, `<estado>_1.png`, ... (o `<estado>_1.png`, `<estado>_2.png`, ...)
   - O en subcarpetas: `<estado>/0.png`, `<estado>/1.png`, ...
2. **Spritesheet horizontal**:
   - `<estado>_sheet.png` o `<estado>_strip.png`
3. **PNG estático por estado**:
   - `<estado>.png` (Kitsu aplica poses suaves de respiración, rebote musical, flotación y habla).

### Parpadeo Opcional (`idle`)
- `idle_blink.png` o `blink.png`: parpadea brevemente cada ~4.2 segundos mientras el estado es `idle`.

### Metadatos Opcionales (`anim.json`)
```json
{
  "idle_ms": 420,
  "music_ms": 170,
  "thinking_ms": 280,
  "chatting_ms": 140,
  "talking_frames": 4,
  "fps": 24
}
```

## Cómo Alternar Entre Modo Widget y Asistente PNG

- **Desde Ajustes (GUI)**: Clic izquierdo en Kitsu -> pestaña **Ajustes** -> **Modo de Visualizacion**: **`Widget Compacto`** | **`Asistente PNG`**.
- **Atajo directo**: **`Shift + Clic derecho`** sobre Kitsu alterna en caliente entre ambos modos y guarda la preferencia.
- **Desde terminal**:
  ```bash
  ./run.sh --mode widget
  ./run.sh --mode assistant
  ```

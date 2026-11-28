# Suite Híbrida Lua 5.3 + GTK3 (`lib/`)

Módulos Lua que implementan la interfaz gráfica completa de escritorio (chat, mini-reproductor, letras LRC, burbujas, menú contextual de texto, temas y agente OpenClaw).

---

## Módulos Principales

| Módulo | Función |
| :--- | :--- |
| `main.lua` | Punto de entrada (`--mode`, `--theme`, `--assistant-dir`), inicialización de GTK3/temas y cierre limpio del servidor LLM. |
| `config.lua` | Esquema de configuración y persistencia en `~/.config/kitsu/config.json`. Por defecto: modo `assistant`, modelo `LFM3-1.7B-Q4_K_M.gguf`, `threads = 3` (acotado `1..3`), `ctx_size = 2048`. |
| `widget.lua` | Ventana principal flotante, máquina de estados contextuales, alzado inmediato al tocar/mantener presionado (`dragged`), caída por gravedad (`falling`) y caminata (`walking`). |
| `png_animator.lua` | Motor de sprites PNG para modo `assistant`: carga [`../assets/states/`](../assets/states/README.md) y [`../assets/assistant/`](../assets/assistant/README.md), calcula poses, parpadeo natural y animación de habla. |
| `wayland_layer.lua` | Adaptador Lua hacia `lib/kitsu_layer_shell.so` para posicionar ventanas GTK3 sobre `zwlr_layer_shell_v1` con fallback transparente a X11. |

## Inferencia y Modelos

| Módulo | Función |
| :--- | :--- |
| `ai_engine.lua` | Cliente unificado para `llama-server` local (`127.0.0.1:9931`, `LFM3-1.7B-Q4_K_M.gguf`, máximo 3 hilos, `nice -n 15`, `--reasoning off --reasoning-budget 0`) y APIs Cloud (OpenAI, Gemini, Anthropic, OpenRouter, Custom). |
| `model_manager.lua` | Verificación de cabecera `GGUF`, descarga asíncrona con progreso e integridad para `LFM3-1.7B-Q4_K_M.gguf`. |
| `ollama.lua` | Alias de compatibilidad hacia `ai_engine.lua`. |
| `openclaw_agent.lua` | Bucle de agente ReAct, manejo de comandos `/` y ejecución de habilidades en [`skills/`](skills/README.md). |

## Interfaz, Multimedia y Utilidades

| Módulo | Función |
| :--- | :--- |
| `chat.lua` | Panel flotante de chat con streaming visual y menú de configuración de 6 pestañas. |
| `player.lua` | Mini-reproductor acoplado al personaje con controles de reproducción y volumen. |
| `mpris.lua` | Puente D-Bus/MPRIS2 para Spotify y YouTube Music. |
| `lyrics.lua` / `lyrics_bubble.lua` | Cliente LRCLIB asíncrono con caché local y burbuja de letras sincronizadas. |
| `text_popup.lua` | Menú flotante contextual al seleccionar texto (corregir, formalizar, resumir, traducir). |
| `bubbles.lua` | Burbujas dinámicas de telemetría (clima, cripto, divisas, sistema). |
| `fetchers.lua` | Obtención asíncrona de datos web y métricas locales. |
| `dbus_listener.lua` | Observador de notificaciones Freedesktop / KDE Connect. |
| `launcher.lua` | Lanzador radial de acciones rápidas. |
| `theme_manager.lua` / `theme_downloader.lua` | Carga en caliente de temas en [`../themes/`](../themes/README.md) e instalación desde `.zip`. |
| `avatar_customizer.lua` / `avatar_manager.lua` | Recorte 1:1 y redimensionado de avatar personalizado vía GUI o CLI. |
| `animator.lua`, `icons.lua`, `utils.lua`, `json.lua` | Motor de interpolación GLib, renderizado vectorial Cairo (cero emojis), geometría y parser JSON en Lua puro. |

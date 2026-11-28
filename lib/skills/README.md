# Habilidades del Agente OpenClaw (`lib/skills/`)

Este directorio implementa las capacidades modulares que utiliza [`../openclaw_agent.lua`](../openclaw_agent.lua) y el menú contextual [`../text_popup.lua`](../text_popup.lua).

---

## Infraestructura

| Archivo | Función |
| :--- | :--- |
| `base.lua` | Utilidades asíncronas sobre `Gio.Subprocess` con timeouts y reintentos sin bloquear GTK3. |
| `manager.lua` | Carga perezosa (*lazy loading*) y despacho de habilidades según las preferencias de `config.skills`. |

## Habilidades Disponibles

| Archivo | Identificador / Uso | Descripción |
| :--- | :--- | :--- |
| `writing.lua` | Corrección y estilo | Reescritura, ortografía, formalización, resumen, expansión y simplificación de texto usando `LFM3-1.7B-Q4_K_M.gguf` o API Cloud. |
| `system_info.lua` | `/sys` / `system_info` | Telemetría en tiempo real de CPU, memoria del sistema y RSS del widget. |
| `media_control.lua` | `media_control` | Control de reproducción MPRIS2 (play/pause, siguiente, anterior, volumen). |
| `web_search.lua` | `web_search` | Consultas rápidas vía DuckDuckGo. |
| `bash.lua` | `bash` | Ejecución controlada de comandos de shell en segundo plano. |
| `app_launch.lua` | `app_launch` | Lanzamiento de aplicaciones de escritorio con sanitización de argumentos. |
| `screenshot.lua` | `/shot` / `screenshot` | Captura de pantalla del escritorio. |
| `notify.lua` | `notify` | Emisión de notificaciones del sistema sin emojis. |
| `openclaw_gateway.lua` | `openclaw_gateway` | Integración IPC con el gateway OpenClaw (`127.0.0.1:18789`). |

---

## Convenciones para Nuevas Habilidades

1. Usa siempre `Gio.Subprocess` vectorizado (vía `skills.base`) en lugar de `os.execute` con cadenas interpoladas.
2. Mantén salidas limpias sin emojis Unicode.
3. Registra la habilidad en `manager.lua` y su interruptor booleano en `lib/config.lua`.

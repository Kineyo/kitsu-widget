# Protocolos Wayland XML (`protocols/`)

Especificaciones XML utilizadas por `wayland-scanner` durante la compilación en [`../Makefile`](../Makefile) para generar los encabezados `build/proto/*-client-protocol.h` y código cliente `build/proto/*-protocol.c`.

---

## Protocolos Incluidos

| Archivo XML | Uso en Kitsu |
| :--- | :--- |
| `wlr-layer-shell-unstable-v1.xml` | Crea superficies en capa `OVERLAY` / `TOP` sin decoración ni robo de foco (usado por `src/wayland_ui.c` y `src/kitsu_layer_shell.c`). |
| `xdg-shell.xml` | Dependencia base requerida por `wlr-layer-shell-unstable-v1.xml`. |
| `ext-foreign-toplevel-list-v1.xml` | Lista de ventanas activas en compositores Wayland modernos (ej. COSMIC). |
| `cosmic-toplevel-info-unstable-v1.xml` | Metadatos de estado activado, título y `app_id` en Pop!_OS COSMIC. |
| `cosmic-workspace-unstable-v1.xml` | Definiciones de espacios de trabajo requeridas por los protocolos COSMIC. |
| `ext-workspace-v1.xml` | Protocolo estándar de espacios de trabajo Wayland. |
| `wlr-foreign-toplevel-management-unstable-v1.xml` | Respaldo de seguimiento de ventana activa para compositores wlroots (Sway, Hyprland, etc.). |

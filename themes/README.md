# Temas Modulares y Personalidades (`themes/`)

Sistema de temas en caliente para la suite Lua 5.3 + GTK3/Cairo ([`../lib/theme_manager.lua`](../lib/theme_manager.lua)). Permite cambiar colores, CSS GTK3, geometría y *system prompt* de la IA sin reiniciar ni modificar código.

---

## Temas Incluidos

| Carpeta | Nombre | Descripción |
| :--- | :--- | :--- |
| `default/` | Titanium Slate | Paleta neutra profesional grafito/obsidiana con alto contraste en modo claro y oscuro. |
| `navi_lain/` | Lain // NAVI (Copland OS) | Estética monocromática cyber-noir inspirada en *Serial Experiments Lain*, con sprites y avatar propios en `navi_lain/assets/`. |
| `template/` | Plantilla de Tema | Esqueleto base y guía completa en [`template/README.md`](template/README.md) para crear nuevos temas. |

## Rutas de Resolución y Uso

- Temas del sistema: `themes/<id>/`
- Temas de usuario: `~/.config/kitsu/themes/<id>/`
- Selección en vivo: **Ajustes -> General -> Tema Visual**, por CLI (`./run.sh --theme navi_lain`) o con `KITSU_THEME=default`.
- Descarga de paquetes `.zip` de temas desde la UI vía [`../lib/theme_downloader.lua`](../lib/theme_downloader.lua).

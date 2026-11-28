# Empaquetado Multiplataforma (`packaging/`)

Especificaciones y scripts para distribuir Kitsu en distintas plataformas, complementados por el flujo automatizado en [`.github/workflows/release.yml`](../.github/workflows/release.yml) y [`../scripts/build_packages.sh`](../scripts/build_packages.sh).

---

## Recetas por Plataforma

| Carpeta / Archivo | Plataforma | Formato |
| :--- | :--- | :--- |
| `arch/PKGBUILD` | Arch Linux / Manjaro / EndeavourOS | Paquete `pacman` (`.pkg.tar.zst`) |
| `macos/build_dmg.sh` | macOS (Apple Silicon / Intel) | App bundle + `.dmg` / `.pkg` |
| `windows/installer.nsi` | Windows x64 | Instalador NSIS (`.exe`) |

Para construir `.deb` y `.tar.gz` en Debian / Ubuntu / Pop!_OS:
```bash
./scripts/build_packages.sh
```

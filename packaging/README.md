# Empaquetado Multiplataforma (`packaging/`)

Especificaciones y plantillas para distribuir **Kitsu v4.0.0** (compilado nativamente con **Blood v0.0.29**, sin dependencias de `lua53`, `lua-lgi` ni `cmake`), complementadas por [`.github/workflows/release.yml`](../.github/workflows/release.yml) y [`../scripts/build_packages.sh`](../scripts/build_packages.sh).

---

## Recetas y Plantillas

| Carpeta / Archivo | Plataforma / Propósito | Formato |
| :--- | :--- | :--- |
| `arch/PKGBUILD` | Arch Linux / Manjaro / EndeavourOS | Paquete `pacman` (`.pkg.tar.zst`) |
| `linux/kitsu.desktop` | Escritorios Linux compatibles con XDG | Entrada `.desktop` |
| `systemd/kitsu.service` | Sesión de usuario Linux (`systemd --user`) | Unidad `systemd` |
| `macos/build_dmg.sh` | macOS (Apple Silicon / Intel) | App bundle + `.dmg` / `.pkg` |
| `windows/installer.nsi` | Windows x64 | Instalador NSIS (`.exe`) |

Para construir `.deb` y `.tar.gz` en Debian / Ubuntu / Pop!_OS:
```bash
./scripts/build_packages.sh
```

Para habilitar el servicio de usuario en Linux:
```bash
mkdir -p ~/.config/systemd/user
cp packaging/systemd/kitsu.service ~/.config/systemd/user/
systemctl --user daemon-reload
systemctl --user enable --now kitsu.service
```

#!/usr/bin/env bash
# ============================================================================
# build_packages.sh - Builds Kitsu v4.0.0 Packages Locally (Blood v0.0.29)
# Outputs in dist/:
#   1. kitsu_4.0.0_amd64.deb (Debian / Ubuntu / Pop!_OS package)
#   2. kitsu-4.0.0-linux-x86_64.tar.gz (Universal portable tarball)
# ============================================================================
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DIST_DIR="${ROOT_DIR}/dist"
VERSION="4.0.0"
ARCH="$(dpkg --print-architecture 2>/dev/null || echo amd64)"
export PATH="$HOME/.blood/bin:$HOME/.local/bin:$PATH"

echo "[1/4] Building unified Kitsu v${VERSION} Blood binary..."
mkdir -p "${DIST_DIR}"
make -C "${ROOT_DIR}" all >/dev/null

if [ ! -x "${ROOT_DIR}/bin/kitsu" ]; then
    echo "[FAIL] bin/kitsu not found after make all." >&2
    exit 1
fi

copy_assets_clean() {
    local dst="$1"
    mkdir -p "$dst"
    for item in "${ROOT_DIR}/assets/"*; do
        local base
        base="$(basename "$item")"
        if [ "$base" = "backup_v3" ]; then
            continue
        fi
        cp -a "$item" "$dst/"
    done
}

echo "[2/4] Building Debian / Ubuntu / Pop!_OS package (.deb)..."
DEB_STAGE="$(mktemp -d)"
mkdir -p "${DEB_STAGE}/DEBIAN"
mkdir -p "${DEB_STAGE}/opt/kitsu/bin"
mkdir -p "${DEB_STAGE}/opt/kitsu/lib/native"
mkdir -p "${DEB_STAGE}/opt/kitsu/assets"
mkdir -p "${DEB_STAGE}/opt/kitsu/themes"
mkdir -p "${DEB_STAGE}/opt/kitsu/models"
mkdir -p "${DEB_STAGE}/usr/local/bin"
mkdir -p "${DEB_STAGE}/usr/share/applications"

for b in kitsu kitsu-power kitsu-avatar llama-server; do
    [ -f "${ROOT_DIR}/bin/${b}" ] && cp -a "${ROOT_DIR}/bin/${b}" "${DEB_STAGE}/opt/kitsu/bin/"
done
ln -sf kitsu "${DEB_STAGE}/opt/kitsu/bin/kitsu-widget"
chmod 755 "${DEB_STAGE}/opt/kitsu/bin/"* 2>/dev/null || true

cp -a "${ROOT_DIR}/lib/native/"* "${DEB_STAGE}/opt/kitsu/lib/native/" 2>/dev/null || true
copy_assets_clean "${DEB_STAGE}/opt/kitsu/assets"
cp -a "${ROOT_DIR}/themes/"* "${DEB_STAGE}/opt/kitsu/themes/" 2>/dev/null || true

ln -sf /opt/kitsu/bin/kitsu "${DEB_STAGE}/usr/local/bin/kitsu"
ln -sf /opt/kitsu/bin/kitsu-widget "${DEB_STAGE}/usr/local/bin/kitsu-widget"
ln -sf /opt/kitsu/bin/kitsu-power "${DEB_STAGE}/usr/local/bin/kitsu-power"
ln -sf /opt/kitsu/bin/kitsu-avatar "${DEB_STAGE}/usr/local/bin/kitsu-avatar"
ln -sf /opt/kitsu/bin/kitsu "${DEB_STAGE}/usr/local/bin/qwen-widget"
ln -sf /opt/kitsu/bin/kitsu-power "${DEB_STAGE}/usr/local/bin/qwen-power"

cat > "${DEB_STAGE}/usr/share/applications/kitsu.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Kitsu
GenericName=Desktop AI Companion
Comment=Native Blood v0.0.29 Desktop AI Companion with embedded llama.cpp and synced LRC lyrics
Exec=/opt/kitsu/bin/kitsu
Icon=/opt/kitsu/assets/icon.png
Terminal=false
StartupNotify=false
Categories=Utility;Office;AudioVideo;
EOF

cat > "${DEB_STAGE}/DEBIAN/control" <<EOF
Package: kitsu
Version: ${VERSION}
Section: utils
Priority: optional
Architecture: ${ARCH}
Depends: libgtk-3-0t64 | libgtk-3-0, libgtk-layer-shell0, libwayland-client0, libsystemd0, libcairo2, libpango-1.0-0, libpangocairo-1.0-0, libgdk-pixbuf-2.0-0, libglib2.0-0t64 | libglib2.0-0, libc6, curl
Maintainer: Kitsu Engineering <dev@kitsu.local>
Description: Kitsu - Native Blood Desktop AI Companion & Media Suite (LFM3-1.7B, Wayland + GTK3)
 Single-binary Blood v0.0.29 desktop companion with 20 canonical Flow states,
 synced LRC lyrics, reactive telemetry commentary, writing skills popup,
 OpenClaw agent, and embedded llama.cpp inference with LFM3-1.7B.
EOF

cat > "${DEB_STAGE}/DEBIAN/postinst" <<'EOF'
#!/usr/bin/env bash
set -e
chmod -R 755 /opt/kitsu/bin
mkdir -p /opt/kitsu/models
chmod 755 /opt/kitsu/models 2>/dev/null || true
ln -sf /opt/kitsu/bin/kitsu /usr/local/bin/kitsu 2>/dev/null || true
ln -sf /opt/kitsu/bin/kitsu-widget /usr/local/bin/kitsu-widget 2>/dev/null || true
ln -sf /opt/kitsu/bin/kitsu-power /usr/local/bin/kitsu-power 2>/dev/null || true
ln -sf /opt/kitsu/bin/kitsu-avatar /usr/local/bin/kitsu-avatar 2>/dev/null || true
echo "[kitsu] Installed v4.0.0 in /opt/kitsu. Place GGUF models in /opt/kitsu/models or ~/.local/share/kitsu/models."
exit 0
EOF
chmod 755 "${DEB_STAGE}/DEBIAN/postinst"

DEB_OUT="${DIST_DIR}/kitsu_${VERSION}_${ARCH}.deb"
dpkg-deb --build --root-owner-group "${DEB_STAGE}" "${DEB_OUT}" >/dev/null
rm -rf "${DEB_STAGE}"
echo "  -> Created: ${DEB_OUT}"

echo "[3/4] Building Universal Portable Tarball (.tar.gz)..."
TAR_STAGE="$(mktemp -d)"
PORTABLE_DIR="${TAR_STAGE}/kitsu-${VERSION}"
mkdir -p "${PORTABLE_DIR}/bin"
mkdir -p "${PORTABLE_DIR}/lib/native"
mkdir -p "${PORTABLE_DIR}/assets"
mkdir -p "${PORTABLE_DIR}/themes"
mkdir -p "${PORTABLE_DIR}/models"

for b in kitsu kitsu-power kitsu-avatar llama-server; do
    [ -f "${ROOT_DIR}/bin/${b}" ] && cp -a "${ROOT_DIR}/bin/${b}" "${PORTABLE_DIR}/bin/"
done
ln -sf kitsu "${PORTABLE_DIR}/bin/kitsu-widget"
chmod 755 "${PORTABLE_DIR}/bin/"* 2>/dev/null || true

cp -a "${ROOT_DIR}/lib/native/"* "${PORTABLE_DIR}/lib/native/" 2>/dev/null || true
copy_assets_clean "${PORTABLE_DIR}/assets"
cp -a "${ROOT_DIR}/themes/"* "${PORTABLE_DIR}/themes/" 2>/dev/null || true
cp -a "${ROOT_DIR}/install.sh" "${PORTABLE_DIR}/"
cp -a "${ROOT_DIR}/run.sh" "${PORTABLE_DIR}/"
cp -a "${ROOT_DIR}/README.md" "${PORTABLE_DIR}/"

TAR_OUT="${DIST_DIR}/kitsu-${VERSION}-linux-x86_64.tar.gz"
tar -C "${TAR_STAGE}" -czf "${TAR_OUT}" "kitsu-${VERSION}"
rm -rf "${TAR_STAGE}"
echo "  -> Created: ${TAR_OUT}"

echo "[4/4] Package build complete:"
ls -lh "${DIST_DIR}"

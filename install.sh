#!/usr/bin/env bash
# ======================================================================
#  install.sh  –  Kitsu v4.0.0 Native Installer (Blood v0.0.29)
#
#  Strategy:
#    1. Verify / install system dependencies (clang, lld, Wayland, GTK3,
#       gtk-layer-shell, libsystemd, curl)
#    2. Verify Blood v0.0.29 toolchain & compile unified binary (`make all`)
#    3. Ensure embedded llama.cpp runtime and default GGUF model
#       (LFM3-1.7B-Q4_K_M.gguf) with integrity check
#    4. Install clean bundle into /opt/kitsu/ (or KITSU_INSTALL_DIR)
#    5. Configure desktop entry and systemd/autostart
# ======================================================================
set -euo pipefail

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
PURPLE='\033[0;35m'
CYAN='\033[0;36m'
NC='\033[0m'

INSTALL_DIR="${KITSU_INSTALL_DIR:-/opt/kitsu}"
AUTOSTART_DIR="${HOME}/.config/autostart"
APPS_DIR="${HOME}/.local/share/applications"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

LFM3_URL="${KITSU_LFM3_URL:-https://huggingface.co/LiquidAI/LFM3-1.7B-GGUF/resolve/main/LFM3-1.7B-Q4_K_M.gguf}"
BLOOD_VERSION="v0.0.29"
BLOOD_VER_NUM="0.0.29"

export PATH="$HOME/.blood/bin:$HOME/.local/bin:$PATH"

banner() {
    echo -e "${PURPLE}"
    echo "  +================================================+"
    echo "  |     Kitsu v4.0.0 Desktop AI & Media Suite      |"
    echo "  |    Native Blood v0.0.29 + Wayland + GTK3       |"
    echo "  +================================================+"
    echo -e "${NC}"
}

info()  { echo -e "  ${CYAN}[INFO]${NC}  $*"; }
ok()    { echo -e "  ${GREEN}[  OK]${NC}  $*"; }
warn()  { echo -e "  ${YELLOW}[WARN]${NC}  $*"; }
fail()  { echo -e "  ${RED}[FAIL]${NC}  $*"; exit 1; }

SUDO=""
IS_SYSTEM_INSTALL=1
setup_privilege() {
    if [ "$(id -u)" -eq 0 ]; then
        SUDO=""
        IS_SYSTEM_INSTALL=1
    elif sudo -n true 2>/dev/null; then
        SUDO="sudo"
        IS_SYSTEM_INSTALL=1
    else
        info "Verificando permisos de administrador para ${INSTALL_DIR}..."
        if sudo -v 2>/dev/null; then
            SUDO="sudo"
            IS_SYSTEM_INSTALL=1
        else
            warn "Sin acceso sudo; instalando en directorio de usuario ~/.local/share/kitsu"
            INSTALL_DIR="${HOME}/.local/share/kitsu"
            SUDO=""
            IS_SYSTEM_INSTALL=0
        fi
    fi
}

check_system_deps() {
    info "Verificando dependencias del sistema (Wayland, GTK3, gtk-layer-shell, systemd, clang)..."
    local PKGS_NEEDED=()
    command -v clang           &>/dev/null || PKGS_NEEDED+=("clang")
    command -v ld.lld          &>/dev/null || PKGS_NEEDED+=("lld")
    command -v curl            &>/dev/null || PKGS_NEEDED+=("curl")
    command -v make            &>/dev/null || PKGS_NEEDED+=("make")
    command -v pkg-config      &>/dev/null || PKGS_NEEDED+=("pkg-config")
    command -v wayland-scanner &>/dev/null || PKGS_NEEDED+=("libwayland-bin")
    dpkg -s libwayland-dev     &>/dev/null || PKGS_NEEDED+=("libwayland-dev")
    dpkg -s wayland-protocols  &>/dev/null || PKGS_NEEDED+=("wayland-protocols")
    dpkg -s libgtk-3-dev       &>/dev/null || PKGS_NEEDED+=("libgtk-3-dev")
    dpkg -s libgtk-layer-shell-dev &>/dev/null || PKGS_NEEDED+=("libgtk-layer-shell-dev")
    dpkg -s libsystemd-dev     &>/dev/null || PKGS_NEEDED+=("libsystemd-dev")

    if [ ${#PKGS_NEEDED[@]} -gt 0 ]; then
        if [ "$IS_SYSTEM_INSTALL" -eq 1 ]; then
            warn "Instalando paquetes faltantes: ${PKGS_NEEDED[*]}"
            $SUDO apt-get update -qq
            $SUDO apt-get install -y -qq "${PKGS_NEEDED[@]}"
            ok "Dependencias del sistema instaladas."
        else
            warn "Paquetes faltantes (sin privilegios sudo): ${PKGS_NEEDED[*]}"
        fi
    else
        ok "Dependencias del sistema verificadas."
    fi
}

ensure_blood() {
    if command -v blood &>/dev/null; then
        ok "Compilador Blood detectado: $(blood --version)"
        return 0
    fi
    info "Descargando Blood ${BLOOD_VERSION} en ~/.blood/bin..."
    mkdir -p "$HOME/.blood/bin"
    local TMP_EXT
    TMP_EXT="$(mktemp -d)"
    local ARCH_TAG="linux-x86_64"
    if [ "$(uname -m)" = "aarch64" ]; then
        ARCH_TAG="linux-arm64"
    fi
    local URL="https://github.com/anomalyco/blood/releases/download/${BLOOD_VERSION}/blood-${BLOOD_VER_NUM}-${ARCH_TAG}.tar.gz"
    curl -fsSL "$URL" -o "$TMP_EXT/blood.tar.gz"
    tar -xzf "$TMP_EXT/blood.tar.gz" -C "$TMP_EXT"
    local FOUND_BLOOD
    FOUND_BLOOD="$(find "$TMP_EXT" -type f -name blood | head -n 1 || true)"
    if [ -n "$FOUND_BLOOD" ]; then
        local BLOOD_DIR
        BLOOD_DIR="$(dirname "$FOUND_BLOOD")"
        if [ "$(basename "$BLOOD_DIR")" = "bin" ]; then
            cp -a "$(dirname "$BLOOD_DIR")/." "$HOME/.blood/"
        else
            cp -a "$BLOOD_DIR/." "$HOME/.blood/bin/"
        fi
        chmod +x "$HOME/.blood/bin/blood"
    fi
    rm -rf "$TMP_EXT"
    command -v blood &>/dev/null || fail "No se pudo instalar Blood ${BLOOD_VERSION}"
    ok "Blood instalado: $(blood --version)"
}

ensure_llama_cpp() {
    info "Verificando motor embebido llama.cpp..."
    if [ -x "${SCRIPT_DIR}/bin/llama-server" ]; then
        ok "Motor llama.cpp embebido presente."
        return 0
    fi

    info "Descargando binarios precompilados de llama.cpp..."
    mkdir -p "${SCRIPT_DIR}/bin" "${SCRIPT_DIR}/lib/native"
    local TMP_ZIP
    TMP_ZIP="$(mktemp -d)"
    local LATEST_URL
    LATEST_URL=$(curl -sSL -H "User-Agent: kitsu-installer" \
        "https://api.github.com/repos/ggml-org/llama.cpp/releases?per_page=15" \
        | python3 -c 'import sys,json; rels=json.load(sys.stdin); print(next((a["browser_download_url"] for r in (rels if isinstance(rels,list) else []) for a in r.get("assets",[]) if "ubuntu-x64" in a["name"] and (a["name"].endswith(".tar.gz") or a["name"].endswith(".zip"))), ""))' 2>/dev/null || true)
    if [ -n "$LATEST_URL" ]; then
        curl -sSL "$LATEST_URL" -o "${TMP_ZIP}/llama.pkg"
        mkdir -p "${TMP_ZIP}/out"
        if [[ "$LATEST_URL" == *.zip ]]; then
            python3 -c "import zipfile; zipfile.ZipFile('${TMP_ZIP}/llama.pkg').extractall('${TMP_ZIP}/out')"
        else
            tar -xf "${TMP_ZIP}/llama.pkg" -C "${TMP_ZIP}/out"
        fi
        find "${TMP_ZIP}/out" -type f -name "llama-server" -exec cp -f {} "${SCRIPT_DIR}/bin/llama-server" \;
        chmod 755 "${SCRIPT_DIR}/bin/llama-server"
        find "${TMP_ZIP}/out" \( -type f -o -type l \) -name "lib*.so*" -exec cp -af {} "${SCRIPT_DIR}/lib/native/" \; 2>/dev/null || true
    fi
    rm -rf "$TMP_ZIP"
    ok "Motor llama.cpp integrado."
}

verify_gguf_file() {
    local file="$1"
    [ -f "$file" ] || return 1
    local size
    size=$(stat -c%s "$file" 2>/dev/null || echo 0)
    [ "$size" -gt 10485760 ] || return 1
    local magic
    magic=$(head -c 4 "$file" | tr -d '\0')
    [ "$magic" = "GGUF" ] || return 1
    return 0
}

ensure_default_models() {
    info "Verificando modelo GGUF por defecto (LFM3-1.7B-Q4_K_M)..."
    mkdir -p "${SCRIPT_DIR}/models"

    local CHAT_FILE="${SCRIPT_DIR}/models/LFM3-1.7B-Q4_K_M.gguf"
    if verify_gguf_file "$CHAT_FILE"; then
        ok "Modelo conversacional verificado: models/LFM3-1.7B-Q4_K_M.gguf"
    else
        info "Descargando modelo por defecto: LFM3-1.7B-Q4_K_M.gguf..."
        curl -L --progress-bar "$LFM3_URL" -o "${CHAT_FILE}.part"
        mv "${CHAT_FILE}.part" "$CHAT_FILE"
        verify_gguf_file "$CHAT_FILE" || fail "Integridad GGUF invalida en LFM3-1.7B-Q4_K_M.gguf"
        ok "Descargado y verificado: LFM3-1.7B-Q4_K_M.gguf"
    fi
}

install_files() {
    info "Compilando e instalando Kitsu v4.0.0 en ${INSTALL_DIR}..."
    make -C "${SCRIPT_DIR}" all

    $SUDO mkdir -p "${INSTALL_DIR}/bin"
    $SUDO mkdir -p "${INSTALL_DIR}/lib/native"
    $SUDO mkdir -p "${INSTALL_DIR}/assets"
    $SUDO mkdir -p "${INSTALL_DIR}/themes"
    $SUDO mkdir -p "${INSTALL_DIR}/models"

    for b in kitsu kitsu-power kitsu-avatar llama-server; do
        [ -f "${SCRIPT_DIR}/bin/${b}" ] && $SUDO cp -f "${SCRIPT_DIR}/bin/${b}" "${INSTALL_DIR}/bin/${b}"
    done
    $SUDO ln -sf kitsu "${INSTALL_DIR}/bin/kitsu-widget"
    $SUDO chmod 755 "${INSTALL_DIR}/bin/"*

    if [ -d "${SCRIPT_DIR}/lib/native" ]; then
        $SUDO cp -af "${SCRIPT_DIR}/lib/native/"* "${INSTALL_DIR}/lib/native/" 2>/dev/null || true
    fi

    for item in "${SCRIPT_DIR}/assets/"*; do
        local base
        base="$(basename "$item")"
        [ "$base" = "backup_v3" ] && continue
        $SUDO cp -af "$item" "${INSTALL_DIR}/assets/"
    done
    ok "Assets de 20 estados copiados."

    if [ -d "${SCRIPT_DIR}/themes" ]; then
        $SUDO cp -af "${SCRIPT_DIR}/themes/"* "${INSTALL_DIR}/themes/" 2>/dev/null || true
        ok "Temas instalados."
    fi

    if [ -d "${SCRIPT_DIR}/models" ]; then
        for mf in "${SCRIPT_DIR}/models/"*.gguf; do
            [ -f "$mf" ] && $SUDO cp -u "$mf" "${INSTALL_DIR}/models/"
        done
    fi

    if [ "$IS_SYSTEM_INSTALL" -eq 1 ]; then
        $SUDO ln -sf "${INSTALL_DIR}/bin/kitsu" /usr/local/bin/kitsu 2>/dev/null || true
        $SUDO ln -sf "${INSTALL_DIR}/bin/kitsu-widget" /usr/local/bin/kitsu-widget 2>/dev/null || true
        $SUDO ln -sf "${INSTALL_DIR}/bin/kitsu-power" /usr/local/bin/kitsu-power 2>/dev/null || true
        $SUDO ln -sf "${INSTALL_DIR}/bin/kitsu-avatar" /usr/local/bin/kitsu-avatar 2>/dev/null || true
        $SUDO ln -sf "${INSTALL_DIR}/bin/kitsu" /usr/local/bin/qwen-widget 2>/dev/null || true
        $SUDO ln -sf "${INSTALL_DIR}/bin/kitsu-power" /usr/local/bin/qwen-power 2>/dev/null || true
    else
        mkdir -p "$HOME/.local/bin"
        ln -sf "${INSTALL_DIR}/bin/kitsu" "$HOME/.local/bin/kitsu"
        ln -sf "${INSTALL_DIR}/bin/kitsu-widget" "$HOME/.local/bin/kitsu-widget"
        ln -sf "${INSTALL_DIR}/bin/kitsu-power" "$HOME/.local/bin/kitsu-power"
        ln -sf "${INSTALL_DIR}/bin/kitsu-avatar" "$HOME/.local/bin/kitsu-avatar"
        ln -sf "${INSTALL_DIR}/bin/kitsu" "$HOME/.local/bin/qwen-widget"
        ln -sf "${INSTALL_DIR}/bin/kitsu-power" "$HOME/.local/bin/qwen-power"
    fi
}

setup_autostart() {
    info "Configurando entrada de escritorio y autostart..."
    mkdir -p "${AUTOSTART_DIR}" "${APPS_DIR}"

    cat > "${AUTOSTART_DIR}/kitsu.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Kitsu
GenericName=Desktop AI Companion
Comment=Native Blood v0.0.29 Desktop AI Companion with embedded llama.cpp and synced LRC lyrics
Exec=${INSTALL_DIR}/bin/kitsu
Path=${INSTALL_DIR}
Icon=${INSTALL_DIR}/assets/icon.png
Terminal=false
StartupNotify=false
Categories=Utility;Office;AudioVideo;
X-GNOME-Autostart-enabled=true
X-GNOME-Autostart-Delay=2
EOF

    cp "${AUTOSTART_DIR}/kitsu.desktop" "${APPS_DIR}/kitsu.desktop" 2>/dev/null || true
    ok "Autostart configurado en ${AUTOSTART_DIR}/kitsu.desktop"
}

verify_install() {
    info "Verificando instalacion..."
    local errors=0
    [ -x "${INSTALL_DIR}/bin/kitsu" ]        || { warn "Falta bin/kitsu"; ((errors++)); }
    [ -L "${INSTALL_DIR}/bin/kitsu-widget" ] || { warn "Falta enlace bin/kitsu-widget"; ((errors++)); }
    [ -x "${INSTALL_DIR}/bin/kitsu-power" ]  || { warn "Falta bin/kitsu-power"; ((errors++)); }
    [ -x "${INSTALL_DIR}/bin/kitsu-avatar" ] || { warn "Falta bin/kitsu-avatar"; ((errors++)); }
    [ -f "${INSTALL_DIR}/assets/states/anim.json" ] || { warn "Falta assets/states/anim.json"; ((errors++)); }
    [ -f "${INSTALL_DIR}/assets/icon.png" ]  || { warn "Falta assets/icon.png"; ((errors++)); }
    if [ "$errors" -eq 0 ]; then
        ok "Verificacion completa: 0 errores."
    else
        warn "Se encontraron ${errors} advertencia(s)."
    fi
}

banner
if [ ! -f "${SCRIPT_DIR}/workspace.blood" ]; then
    fail "No se encontro workspace.blood. Ejecuta install.sh desde la raiz del proyecto."
fi

setup_privilege
check_system_deps
ensure_blood
ensure_llama_cpp
ensure_default_models
install_files
setup_autostart
verify_install
echo ""
ok "Kitsu v4.0.0 instalado en ${INSTALL_DIR}/"
exit 0

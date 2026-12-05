#!/usr/bin/env bash
# ======================================================================
#  install.sh  –  Kitsu v3.0.0 Hybrid Installer (Pop!_OS / Debian / Ubuntu)
#
#  Strategy:
#    1. Verify / install system dependencies (GTK3, LGI, Wayland, X11, GLib, curl)
#    2. Build C11 Wayland engine (`make all`), Lua 5.3 runtime & C/C++ extensions
#    3. Ensure embedded llama.cpp runtime (with lfm3) and default GGUF model
#       (LFM3-1.7B-Q4_K_M.gguf) with progress & GGUF check
#    4. Install embedded bundle into /opt/kitsu/ (or KITSU_INSTALL_DIR)
#    5. Configure desktop entry and autostart
# ======================================================================
set -euo pipefail

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
PURPLE='\033[0;35m'
CYAN='\033[0;36m'
BOLD='\033[1m'
NC='\033[0m'

INSTALL_DIR="${KITSU_INSTALL_DIR:-/opt/kitsu}"
AUTOSTART_DIR="${HOME}/.config/autostart"
APPS_DIR="${HOME}/.local/share/applications"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
LUA_VERSION="5.3.6"
LUA_URL="https://www.lua.org/ftp/lua-${LUA_VERSION}.tar.gz"
LUA_SHA256="fc5fd69bb8736323f026672b1b7235da613d7177e72558893a0bdcd320466d60"

LFM3_URL="${KITSU_LFM3_URL:-https://huggingface.co/LiquidAI/LFM3-1.7B-GGUF/resolve/main/LFM3-1.7B-Q4_K_M.gguf}"
LLAMA_REPO_URL="https://github.com/ggml-org/llama.cpp.git"

export PATH="$HOME/.local/bin:$PATH"

banner() {
    echo -e "${PURPLE}"
    echo "  +================================================+"
    echo "  |     Kitsu v3.0.0 Desktop AI & Media Suite      |"
    echo "  |  C11 Wayland + Lua 5.3 + LFM3-1.7B (llama.cpp) |"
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
    info "Verificando dependencias del sistema..."
    local PKGS_NEEDED=()
    dpkg -s lua-lgi              &>/dev/null || PKGS_NEEDED+=("lua-lgi")
    dpkg -s gir1.2-gtk-3.0       &>/dev/null || PKGS_NEEDED+=("gir1.2-gtk-3.0")
    dpkg -s gir1.2-gdkpixbuf-2.0 &>/dev/null || PKGS_NEEDED+=("gir1.2-gdkpixbuf-2.0")
    dpkg -s gir1.2-pango-1.0     &>/dev/null || PKGS_NEEDED+=("gir1.2-pango-1.0")
    dpkg -s liblua5.3-0          &>/dev/null || PKGS_NEEDED+=("liblua5.3-0")
    command -v curl              &>/dev/null || PKGS_NEEDED+=("curl")
    command -v gcc               &>/dev/null || PKGS_NEEDED+=("gcc")
    command -v g++               &>/dev/null || PKGS_NEEDED+=("g++")
    dpkg -s make                 &>/dev/null || PKGS_NEEDED+=("make")
    command -v cmake             &>/dev/null || PKGS_NEEDED+=("cmake")
    command -v pkg-config        &>/dev/null || PKGS_NEEDED+=("pkg-config")
    dpkg -s libwayland-dev       &>/dev/null || PKGS_NEEDED+=("libwayland-dev")
    dpkg -s wayland-protocols    &>/dev/null || PKGS_NEEDED+=("wayland-protocols")
    command -v wayland-scanner   &>/dev/null || PKGS_NEEDED+=("libwayland-bin")
    if ! dpkg -s libcurl4-openssl-dev &>/dev/null && ! dpkg -s libcurl4-gnutls-dev &>/dev/null; then
        PKGS_NEEDED+=("libcurl4-openssl-dev")
    fi
    dpkg -s libsystemd-dev       &>/dev/null || PKGS_NEEDED+=("libsystemd-dev")
    dpkg -s zlib1g-dev           &>/dev/null || PKGS_NEEDED+=("zlib1g-dev")
    dpkg -s libglib2.0-dev       &>/dev/null || PKGS_NEEDED+=("libglib2.0-dev")
    dpkg -s libx11-dev           &>/dev/null || PKGS_NEEDED+=("libx11-dev")
    dpkg -s libxfixes-dev        &>/dev/null || PKGS_NEEDED+=("libxfixes-dev")
    dpkg -s libxi-dev            &>/dev/null || PKGS_NEEDED+=("libxi-dev")

    if [ ${#PKGS_NEEDED[@]} -gt 0 ]; then
        if [ "$IS_SYSTEM_INSTALL" -eq 1 ]; then
            warn "Instalando paquetes faltantes: ${PKGS_NEEDED[*]}"
            $SUDO apt-get update -qq
            $SUDO apt-get install -y -qq "${PKGS_NEEDED[@]}"
            ok "Dependencias del sistema instaladas."
        else
            warn "Paquetes del sistema faltantes (sin privilegios sudo): ${PKGS_NEEDED[*]}"
        fi
    else
        ok "Dependencias del sistema verificadas."
    fi
}

ensure_lua53() {
    info "Verificando runtime Lua 5.3..."
    local LUA_BIN=""
    for candidate in "${SCRIPT_DIR}/bin/lua5.3" "${SCRIPT_DIR}/build/lua/lua-${LUA_VERSION}/src/lua" "/opt/kitsu/bin/lua5.3" "/opt/qwen-widget/bin/lua5.3" "$HOME/.local/bin/lua5.3" /usr/bin/lua5.3 /usr/local/bin/lua5.3; do
        if [ -x "$candidate" ]; then
            LUA_BIN="$candidate"
            break
        fi
    done

    if [ -n "$LUA_BIN" ]; then
        if "$LUA_BIN" -e "
            package.path='/usr/share/lua/5.3/?.lua;/usr/share/lua/5.3/?/init.lua;'..package.path
            package.cpath='/usr/lib/x86_64-linux-gnu/lua/5.3/?.so;/usr/lib/x86_64-linux-gnu/lua/5.3/?/corelgilua51.so;'..package.cpath
            require('lgi')
        " &>/dev/null; then
            ok "Lua 5.3 + LGI operativo: $LUA_BIN"
            return 0
        fi
    fi

    info "Compilando Lua ${LUA_VERSION} con simbolos exportados (-Wl,-E)..."
    local BUILD_DIR
    BUILD_DIR="$(mktemp -d)"
    (
        cd "$BUILD_DIR"
        curl -sSfL "$LUA_URL" -o lua.tar.gz
        echo "${LUA_SHA256}  lua.tar.gz" | sha256sum -c -
        tar xzf lua.tar.gz
        cd "lua-${LUA_VERSION}/src"
        gcc -std=gnu99 -O2 -Wall -DLUA_COMPAT_5_2 -DLUA_USE_POSIX -DLUA_USE_DLOPEN -c \
            lapi.c lcode.c lctype.c ldebug.c ldo.c ldump.c lfunc.c lgc.c llex.c \
            lmem.c lobject.c lopcodes.c lparser.c lstate.c lstring.c ltable.c \
            ltm.c lundump.c lvm.c lzio.c lauxlib.c lbaselib.c lbitlib.c \
            lcorolib.c ldblib.c liolib.c lmathlib.c loslib.c lstrlib.c \
            ltablib.c lutf8lib.c loadlib.c linit.c lua.c
        ar rcu liblua.a lapi.o lcode.o lctype.o ldebug.o ldo.o ldump.o lfunc.o \
            lgc.o llex.o lmem.o lobject.o lopcodes.o lparser.o lstate.o \
            lstring.o ltable.o ltm.o lundump.o lvm.o lzio.o lauxlib.o \
            lbaselib.o lbitlib.o lcorolib.o ldblib.o liolib.o lmathlib.o \
            loslib.o lstrlib.o ltablib.o lutf8lib.o loadlib.o linit.o
        ranlib liblua.a
        gcc -std=gnu99 -o lua lua.o liblua.a -lm -ldl -Wl,-E
    ) 2>&1 | tail -5

    mkdir -p "$HOME/.local/bin"
    cp "${BUILD_DIR}/lua-${LUA_VERSION}/src/lua" "$HOME/.local/bin/lua5.3"
    chmod 755 "$HOME/.local/bin/lua5.3"
    rm -rf "$BUILD_DIR"
    ok "Lua 5.3 compilado en $HOME/.local/bin/lua5.3"
}

build_native_cpp() {
    info "Verificando capa nativa C/C++ (qwen_native.so + libqwen_mmap_guard.so)..."
    local CMAKE_BIN=""
    if command -v cmake &>/dev/null; then
        CMAKE_BIN="$(command -v cmake)"
    elif [ -x "${SCRIPT_DIR}/build/cmake-bin/bin/cmake" ]; then
        CMAKE_BIN="${SCRIPT_DIR}/build/cmake-bin/bin/cmake"
    fi

    if [ -f "${SCRIPT_DIR}/CMakeLists.txt" ] && [ -n "$CMAKE_BIN" ]; then
        mkdir -p "${SCRIPT_DIR}/build-cmake"
        "$CMAKE_BIN" -S "${SCRIPT_DIR}" -B "${SCRIPT_DIR}/build-cmake" -DCMAKE_BUILD_TYPE=Release >/dev/null
        "$CMAKE_BIN" --build "${SCRIPT_DIR}/build-cmake" -j"$(nproc 2>/dev/null || echo 2)" >/dev/null
        ok "Modulos C/C++ compilados con CMake (build-cmake)."
    else
        info "Compilando modulos C/C++ directamente con g++/gcc..."
        local GLIB_X11_FLAGS=""
        GLIB_X11_FLAGS="$(pkg-config --cflags --libs glib-2.0 gio-2.0 x11 xfixes xi)"
        if [ ! -f "${SCRIPT_DIR}/lib/qwen_native.so" ] || [ "${SCRIPT_DIR}/src/qwen_native.cpp" -nt "${SCRIPT_DIR}/lib/qwen_native.so" ]; then
            # shellcheck disable=SC2086
            g++ -std=c++17 -O2 -fPIC -shared "${SCRIPT_DIR}/src/qwen_native.cpp" \
                -I"${SCRIPT_DIR}/src/include" \
                $GLIB_X11_FLAGS \
                -lpthread -ldl -o "${SCRIPT_DIR}/lib/qwen_native.so"
        fi
        cp -f "${SCRIPT_DIR}/lib/qwen_native.so" "${SCRIPT_DIR}/lib/kitsu_native.so"
        if [ ! -f "${SCRIPT_DIR}/lib/libqwen_mmap_guard.so" ] || [ "${SCRIPT_DIR}/src/qwen_mmap_guard.c" -nt "${SCRIPT_DIR}/lib/libqwen_mmap_guard.so" ]; then
            gcc -O2 -fPIC -shared "${SCRIPT_DIR}/src/qwen_mmap_guard.c" \
                -lpthread -o "${SCRIPT_DIR}/lib/libqwen_mmap_guard.so"
        fi
        if [ ! -x "${SCRIPT_DIR}/bin/kitsu-bin" ] || [ "${SCRIPT_DIR}/src/qwen_runner.cpp" -nt "${SCRIPT_DIR}/bin/kitsu-bin" ]; then
            g++ -std=c++17 -O2 "${SCRIPT_DIR}/src/qwen_runner.cpp" -o "${SCRIPT_DIR}/bin/kitsu-bin"
        fi
        cp -f "${SCRIPT_DIR}/bin/kitsu-bin" "${SCRIPT_DIR}/bin/qwen-widget-bin"
        chmod 755 "${SCRIPT_DIR}/bin/kitsu-bin" "${SCRIPT_DIR}/bin/qwen-widget-bin"
        ok "Modulos C/C++ compilados (qwen_native.so, kitsu_native.so, libqwen_mmap_guard.so, kitsu-bin)."
    fi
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
    elif command -v cmake >/dev/null 2>&1; then
        info "Compilando llama-server desde fuente (${LLAMA_REPO_URL})..."
        git clone --depth 1 "$LLAMA_REPO_URL" "${TMP_ZIP}/llama.cpp"
        cmake -S "${TMP_ZIP}/llama.cpp" -B "${TMP_ZIP}/build" -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DLLAMA_CURL=OFF
        cmake --build "${TMP_ZIP}/build" --target llama-server -j3
        cp -f "${TMP_ZIP}/build/bin/llama-server" "${SCRIPT_DIR}/bin/llama-server"
        chmod 755 "${SCRIPT_DIR}/bin/llama-server"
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
    info "Instalando paquete completo en ${INSTALL_DIR}..."

    if [ -f "${SCRIPT_DIR}/Makefile" ]; then
        make -C "${SCRIPT_DIR}" all || warn "No se pudo compilar bin/kitsu-widget (motor Wayland C11)."
    fi

    $SUDO mkdir -p "${INSTALL_DIR}/bin"
    $SUDO mkdir -p "${INSTALL_DIR}/lib/native"
    $SUDO mkdir -p "${INSTALL_DIR}/lib/skills"
    $SUDO mkdir -p "${INSTALL_DIR}/lua"
    $SUDO mkdir -p "${INSTALL_DIR}/assets/states"
    $SUDO mkdir -p "${INSTALL_DIR}/assets/assistant"
    $SUDO mkdir -p "${INSTALL_DIR}/assets/sprites"
    $SUDO mkdir -p "${INSTALL_DIR}/assets/icons"
    $SUDO mkdir -p "${INSTALL_DIR}/models"

    # Copy Lua modules, C/C++ shared libs, and native llama.cpp libs
    $SUDO cp -r "${SCRIPT_DIR}/lib/"* "${INSTALL_DIR}/lib/"
    $SUDO cp -r "${SCRIPT_DIR}/lua/"*.lua "${INSTALL_DIR}/lua/" 2>/dev/null || true
    ok "Modulos Lua + librerias C/C++ copiados."

    # Copy binaries
    for b in kitsu kitsu-power kitsu-avatar kitsu-bin kitsu-widget qwen-widget qwen-power qwen-avatar qwen-widget-bin llama-server; do
        [ -f "${SCRIPT_DIR}/bin/${b}" ] && $SUDO cp "${SCRIPT_DIR}/bin/${b}" "${INSTALL_DIR}/bin/${b}"
    done
    $SUDO chmod 755 "${INSTALL_DIR}/bin/"*

    # Bundle lua5.3 binary
    local LUA_SRC=""
    for candidate in "$HOME/.local/bin/lua5.3" "${SCRIPT_DIR}/bin/lua5.3" "${SCRIPT_DIR}/build/lua/lua-${LUA_VERSION}/src/lua" /usr/bin/lua5.3 /usr/local/bin/lua5.3; do
        if [ -x "$candidate" ]; then
            LUA_SRC="$candidate"
            break
        fi
    done
    if [ -n "$LUA_SRC" ] && [ "$LUA_SRC" != "${INSTALL_DIR}/bin/lua5.3" ]; then
        $SUDO cp "$LUA_SRC" "${INSTALL_DIR}/bin/lua5.3"
        $SUDO chmod 755 "${INSTALL_DIR}/bin/lua5.3"
    fi

    # Copy assets (sprites + icons + avatar)
    $SUDO cp -r "${SCRIPT_DIR}/assets/"* "${INSTALL_DIR}/assets/" 2>/dev/null || true
    ok "Assets y sprites de estado copiados."

    # Copy themes and templates
    $SUDO mkdir -p "${INSTALL_DIR}/themes"
    if [ -d "${SCRIPT_DIR}/themes" ]; then
        $SUDO cp -r "${SCRIPT_DIR}/themes/"* "${INSTALL_DIR}/themes/" 2>/dev/null || true
        ok "Temas temáticos y plantillas instalados."
    fi

    # Copy GGUF models
    if [ -d "${SCRIPT_DIR}/models" ]; then
        for mf in "${SCRIPT_DIR}/models/"*.gguf; do
            if [ -f "$mf" ]; then
                $SUDO cp -u "$mf" "${INSTALL_DIR}/models/"
            fi
        done
        ok "Modelos GGUF instalados en ${INSTALL_DIR}/models/."
    fi

    if [ "$IS_SYSTEM_INSTALL" -eq 1 ]; then
        $SUDO ln -sf "${INSTALL_DIR}/bin/kitsu" /usr/local/bin/kitsu 2>/dev/null || true
        $SUDO ln -sf "${INSTALL_DIR}/bin/kitsu-widget" /usr/local/bin/kitsu-widget 2>/dev/null || true
        $SUDO ln -sf "${INSTALL_DIR}/bin/kitsu-power" /usr/local/bin/kitsu-power 2>/dev/null || true
        $SUDO ln -sf "${INSTALL_DIR}/bin/kitsu-avatar" /usr/local/bin/kitsu-avatar 2>/dev/null || true
        $SUDO ln -sf "${INSTALL_DIR}/bin/kitsu" /usr/local/bin/qwen-widget 2>/dev/null || true
        $SUDO ln -sf "${INSTALL_DIR}/bin/kitsu-power" /usr/local/bin/qwen-power 2>/dev/null || true
        if [ "${INSTALL_DIR}" != "/opt/qwen-widget" ]; then
            $SUDO ln -sf "${INSTALL_DIR}" /opt/qwen-widget 2>/dev/null || true
        fi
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
Comment=Hybrid Desktop AI Companion with embedded llama.cpp and synced lyrics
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
    [ -x "${INSTALL_DIR}/bin/kitsu" ] || [ -x "${INSTALL_DIR}/bin/qwen-widget" ] || { warn "Falta bin/kitsu"; ((errors++)); }
    [ -x "${INSTALL_DIR}/bin/kitsu-widget" ]      || { warn "Falta bin/kitsu-widget"; ((errors++)); }
    [ -x "${INSTALL_DIR}/bin/llama-server" ]      || { warn "Falta bin/llama-server"; ((errors++)); }
    [ -f "${INSTALL_DIR}/lib/kitsu_layer_shell.so" ] || { warn "Falta lib/kitsu_layer_shell.so"; ((errors++)); }
    [ -f "${INSTALL_DIR}/lib/qwen_native.so" ]    || { warn "Falta lib/qwen_native.so"; ((errors++)); }
    [ -f "${INSTALL_DIR}/lib/libqwen_mmap_guard.so" ] || { warn "Falta lib/libqwen_mmap_guard.so"; ((errors++)); }
    [ -f "${INSTALL_DIR}/lib/main.lua" ]          || { warn "Falta lib/main.lua"; ((errors++)); }
    [ -f "${INSTALL_DIR}/lib/ai_engine.lua" ]     || { warn "Falta lib/ai_engine.lua"; ((errors++)); }
    [ -f "${INSTALL_DIR}/lib/model_manager.lua" ] || { warn "Falta lib/model_manager.lua"; ((errors++)); }
    [ -f "${INSTALL_DIR}/lua/brain.lua" ]         || { warn "Falta lua/brain.lua"; ((errors++)); }
    [ -f "${INSTALL_DIR}/assets/states/anim.json" ] || { warn "Falta assets/states/anim.json"; ((errors++)); }
    [ -f "${INSTALL_DIR}/assets/icon.png" ]       || { warn "Falta assets/icon.png"; ((errors++)); }
    local has_gguf=0
    for mf in "${INSTALL_DIR}/models/"*.gguf; do
        if verify_gguf_file "$mf"; then
            has_gguf=1
            break
        fi
    done
    [ "$has_gguf" -eq 1 ] || { warn "Falta modelo GGUF valido en ${INSTALL_DIR}/models/"; ((errors++)); }

    if [ "$errors" -eq 0 ]; then
        ok "Verificacion completa: 0 errores."
    else
        warn "Se encontraron ${errors} advertencia(s)."
    fi
}

print_summary() {
    echo ""
    echo -e "${GREEN}  +================================================+"
    echo -e "  |         Instalacion Completada con Exito       |"
    echo -e "  +================================================+${NC}"
    echo ""
    echo -e "  ${CYAN}Directorio:${NC}    ${INSTALL_DIR}/"
    echo -e "  ${CYAN}Ejecutable:${NC}    ${INSTALL_DIR}/bin/kitsu (y bin/kitsu-widget)"
    echo -e "  ${CYAN}Motor IA:${NC}      llama.cpp embebido (max 3 hilos, nice -n 15)"
    echo -e "  ${CYAN}Modelo:${NC}        LFM3-1.7B-Q4_K_M.gguf (LiquidAI)"
    echo ""
}

banner
if [ ! -f "${SCRIPT_DIR}/lib/main.lua" ]; then
    fail "No se encontro lib/main.lua. Ejecuta install.sh desde la raiz del proyecto."
fi

setup_privilege
check_system_deps
ensure_lua53
build_native_cpp
ensure_llama_cpp
ensure_default_models
install_files
setup_autostart
verify_install
print_summary
exit 0

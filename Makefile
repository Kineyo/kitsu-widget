CC       := gcc
MULTIARCH := $(shell dpkg-architecture -qDEB_HOST_MULTIARCH 2>/dev/null || $(CC) -print-multiarch 2>/dev/null || echo $$(uname -m)-linux-gnu)
SYSROOT_INC := build/sysroot/usr/include
SYSROOT_LIB := build/sysroot/usr/lib/$(MULTIARCH)
HAS_SYSROOT := $(shell [ -d "$(SYSROOT_INC)" ] && [ -d "$(SYSROOT_LIB)" ] && echo yes || echo no)
HAS_PC      := $(shell command -v pkg-config >/dev/null 2>&1 && echo yes || echo no)

define resolve_pkg
$(eval _PC_OK_$(1) := $(if $(filter yes,$(HAS_PC)),$(shell pkg-config --exists $(2) 2>/dev/null && echo yes || echo no),no))
$(if $(filter yes,$(_PC_OK_$(1))),\
  $(eval $(1)_CFLAGS := $(shell pkg-config --cflags $(2)))\
  $(eval $(1)_LIBS   := $(shell pkg-config --libs $(2))),\
  $(if $(filter yes,$(HAS_SYSROOT)),\
    $(eval $(1)_CFLAGS := -I$(SYSROOT_INC) -I$(SYSROOT_INC)/$(MULTIARCH))\
    $(eval $(1)_LIBS   := -L$(SYSROOT_LIB) -l$(3)),\
    $(eval MISSING_DEPS += $(2))))
endef

MISSING_DEPS :=
$(call resolve_pkg,WL_CLIENT,wayland-client,wayland-client)
$(call resolve_pkg,CURL,libcurl,curl)
$(call resolve_pkg,SYSTEMD,libsystemd,systemd)

PKG_CFLAGS := $(WL_CLIENT_CFLAGS) $(CURL_CFLAGS) $(SYSTEMD_CFLAGS)
PKG_LIBS   := $(WL_CLIENT_LIBS) $(CURL_LIBS) $(SYSTEMD_LIBS)
SYSROOT_LDFLAGS := $(if $(filter yes,$(HAS_SYSROOT)),-L$(SYSROOT_LIB),)

WAYLAND_SCANNER := $(shell command -v wayland-scanner 2>/dev/null || echo build/sysroot/usr/bin/wayland-scanner)

CFLAGS := -std=c11 -O2 -Wall -Wextra -Werror=implicit-function-declaration \
          -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE \
          -Isrc -Isrc/include -Ibuild/proto $(PKG_CFLAGS)
PROTO_CFLAGS := -std=c11 -O2 -fPIC -Wall -Wno-unused-parameter -Ibuild/proto $(WL_CLIENT_CFLAGS)
LDFLAGS := $(PKG_LIBS) $(SYSROOT_LDFLAGS) -lz -lm -lpthread -ldl -Wl,-E

LUA_VER     := 5.3.6
LUA_URL     := https://www.lua.org/ftp/lua-$(LUA_VER).tar.gz
LUA_SHA256  := fc5fd69bb8736323f026672b1b7235da613d7177e72558893a0bdcd320466d60
LUA_DIR     := build/lua
LUA_LIB     := $(LUA_DIR)/liblua.a
LUA_BIN     := $(shell command -v lua5.3 2>/dev/null || echo $(LUA_DIR)/lua-$(LUA_VER)/src/lua)
LUAC_BIN    := $(shell command -v luac5.3 2>/dev/null || echo $(LUA_DIR)/lua-$(LUA_VER)/src/luac)

PROTO_DIR   := protocols
PROTO_GEN   := build/proto

PROTO_XMLS  := \
	xdg-shell \
	wlr-layer-shell-unstable-v1 \
	ext-foreign-toplevel-list-v1 \
	cosmic-toplevel-info-unstable-v1 \
	cosmic-workspace-unstable-v1 \
	ext-workspace-v1 \
	wlr-foreign-toplevel-management-unstable-v1

PROTO_HDRS  := $(patsubst %,$(PROTO_GEN)/%-client-protocol.h,$(PROTO_XMLS))
PROTO_SRCS  := $(patsubst %,$(PROTO_GEN)/%-protocol.c,$(PROTO_XMLS))
PROTO_OBJS  := $(patsubst %,build/obj/proto/%-protocol.o,$(PROTO_XMLS))

APP_SRCS := \
	src/main.c \
	src/config.c \
	src/json_mini.c \
	src/png_loader.c \
	src/render.c \
	src/wayland_ui.c \
	src/sensor_mpris.c \
	src/sensor_premid.c \
	src/rag_llm.c \
	src/lua_bridge.c

APP_OBJS := $(patsubst src/%.c,build/obj/%.o,$(APP_SRCS))
LUA_INC  := $(wildcard src/include/*.h)
TARGET   := bin/kitsu-widget
LAYER_SO := lib/kitsu_layer_shell.so

.PHONY: all clean distclean test check-deps
.SECONDARY: $(PROTO_SRCS)

all: check-deps $(TARGET) $(LAYER_SO)

check-deps:
ifneq ($(strip $(MISSING_DEPS)),)
	$(error Dependencias de desarrollo faltantes: $(MISSING_DEPS). Instala con: sudo apt-get install -y pkg-config libwayland-dev wayland-protocols libwayland-bin libcurl4-openssl-dev libsystemd-dev zlib1g-dev)
endif

$(LUA_LIB):
	@mkdir -p $(LUA_DIR)
	@if [ ! -f $(LUA_DIR)/lua.tar.gz ]; then \
		echo "[LUA] Descargando Lua $(LUA_VER)..."; \
		curl -sSfL "$(LUA_URL)" -o $(LUA_DIR)/lua.tar.gz; \
	fi
	@echo "$(LUA_SHA256)  $(LUA_DIR)/lua.tar.gz" | sha256sum -c -
	@rm -rf $(LUA_DIR)/lua-$(LUA_VER)
	@tar xzf $(LUA_DIR)/lua.tar.gz -C $(LUA_DIR)
	@echo "[LUA] Compilando liblua.a estática..."
	@$(MAKE) -C $(LUA_DIR)/lua-$(LUA_VER)/src generic \
		CC="$(CC)" \
		MYCFLAGS="-O2 -fPIC -DLUA_USE_POSIX -DLUA_USE_DLOPEN" \
		MYLIBS="-ldl" >/dev/null
	@cp $(LUA_DIR)/lua-$(LUA_VER)/src/liblua.a $(LUA_LIB)
	@echo "[LUA] Listo: $(LUA_LIB)"

$(PROTO_GEN)/%-client-protocol.h: $(PROTO_DIR)/%.xml
	@mkdir -p $(PROTO_GEN)
	$(WAYLAND_SCANNER) client-header $< $@

$(PROTO_GEN)/%-protocol.c: $(PROTO_DIR)/%.xml $(PROTO_HDRS)
	@mkdir -p $(PROTO_GEN)
	$(WAYLAND_SCANNER) private-code $< $@

build/obj/proto/%-protocol.o: $(PROTO_GEN)/%-protocol.c $(PROTO_HDRS)
	@mkdir -p build/obj/proto
	$(CC) $(PROTO_CFLAGS) -c $< -o $@

build/obj/%.o: src/%.c src/kitsu.h src/font_es.h $(LUA_INC) $(PROTO_HDRS)
	@mkdir -p build/obj
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET): $(LUA_LIB) $(PROTO_OBJS) $(APP_OBJS)
	@mkdir -p bin
	$(CC) $(APP_OBJS) $(PROTO_OBJS) $(LUA_LIB) -o $@ $(LDFLAGS)
	@chmod 755 $@
	@echo "[BUILD] Binario listo: $@"

$(LAYER_SO): src/kitsu_layer_shell.c $(LUA_INC) $(PROTO_HDRS) build/obj/proto/wlr-layer-shell-unstable-v1-protocol.o build/obj/proto/xdg-shell-protocol.o
	@mkdir -p lib
	$(CC) -std=c11 -O2 -fPIC -shared -Wall -Wextra -Werror=implicit-function-declaration \
		-D_POSIX_C_SOURCE=200809L -Isrc -Isrc/include -Ibuild/proto $(WL_CLIENT_CFLAGS) \
		src/kitsu_layer_shell.c build/obj/proto/wlr-layer-shell-unstable-v1-protocol.o build/obj/proto/xdg-shell-protocol.o \
		-o $@ $(WL_CLIENT_LIBS) -ldl
	@chmod 755 $@
	@echo "[BUILD] Modulo Lua Wayland listo: $@"

clean:
	rm -rf build/obj build/test_c11 $(PROTO_GEN) $(TARGET) $(LAYER_SO)

distclean: clean
	rm -rf $(LUA_DIR)

test: all
	@mkdir -p build
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror=implicit-function-declaration \
		-D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE -Isrc -Isrc/include -Ibuild/proto $(PKG_CFLAGS) \
		tests/test_c11.c src/json_mini.c src/config.c -o build/test_c11 -lm -lpthread
	./build/test_c11
	@LUA_EXEC="$(LUA_BIN)"; \
	if [ ! -x "$$LUA_EXEC" ]; then LUA_EXEC="$(LUA_DIR)/lua-$(LUA_VER)/src/lua"; fi; \
	"$$LUA_EXEC" tests/test_lua.lua
	@echo "[TEST] Verificando sintaxis Lua con luac..."
	@LUAC_EXEC="$(LUAC_BIN)"; \
	if [ ! -x "$$LUAC_EXEC" ]; then LUAC_EXEC="$(LUA_DIR)/lua-$(LUA_VER)/src/luac"; fi; \
	set -e; for f in lua/*.lua lib/*.lua lib/skills/*.lua; do "$$LUAC_EXEC" -p "$$f"; done
	@echo "[TEST] Verificando sintaxis Shell con bash -n..."
	@set -e; for s in run.sh install.sh bin/kitsu bin/kitsu-power bin/kitsu-avatar bin/qwen-widget bin/qwen-power bin/qwen-avatar scripts/*.sh packaging/macos/build_dmg.sh; do \
		if [ -f "$$s" ]; then bash -n "$$s"; fi; \
	done
	@echo "[TEST] Todas las pruebas pasaron correctamente."

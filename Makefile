# ======================================================================
#  Makefile  –  Kitsu v4.0.0 Desktop AI Companion (Blood v0.0.29)
# ======================================================================
export PATH := $(HOME)/.blood/bin:$(HOME)/.local/bin:$(PATH)

BLOOD           := $(shell command -v blood 2>/dev/null || echo $(HOME)/.blood/bin/blood)
WAYLAND_SCANNER := $(shell command -v wayland-scanner 2>/dev/null || echo build/sysroot/usr/bin/wayland-scanner)

PROTO_DIR       := protocols
PROTO_GEN       := build/proto
UI_PROTO_DIR    := pkg/kitsu_ui/ffi/proto

PROTO_XMLS      := \
	xdg-shell \
	xdg-output-unstable-v1 \
	wlr-layer-shell-unstable-v1 \
	ext-foreign-toplevel-list-v1 \
	cosmic-toplevel-info-unstable-v1 \
	cosmic-workspace-unstable-v1 \
	ext-workspace-v1 \
	wlr-foreign-toplevel-management-unstable-v1

PROTO_HDRS      := $(patsubst %,$(PROTO_GEN)/%-client-protocol.h,$(PROTO_XMLS))
PROTO_SRCS      := $(patsubst %,$(PROTO_GEN)/%-protocol.c,$(PROTO_XMLS))
UI_PROTO_HDRS   := $(patsubst %,$(UI_PROTO_DIR)/%-client-protocol.h,$(PROTO_XMLS))
UI_PROTO_SRCS   := $(patsubst %,$(UI_PROTO_DIR)/%-protocol.c,$(PROTO_XMLS))

BLOOD_SRCS      := $(shell find pkg app -type f \( -name '*.blood' -o -name '*.c' -o -name '*.h' \) 2>/dev/null)

TARGET          := bin/kitsu
SYMLINK_WIDGET  := bin/kitsu-widget

.PHONY: all protos check test verify-sprites clean distclean check-deps

all: check-deps protos $(TARGET) $(SYMLINK_WIDGET)

check-deps:
	@command -v "$(BLOOD)" >/dev/null 2>&1 || [ -x "$(BLOOD)" ] || { \
		echo "[ERROR] Compilador Blood v0.0.29 no encontrado en PATH ni en ~/.blood/bin/blood."; \
		exit 1; \
	}
	@command -v "$(WAYLAND_SCANNER)" >/dev/null 2>&1 || [ -x "$(WAYLAND_SCANNER)" ] || { \
		echo "[ERROR] wayland-scanner no encontrado. Instala libwayland-bin."; \
		exit 1; \
	}

protos: $(PROTO_HDRS) $(PROTO_SRCS) $(UI_PROTO_HDRS) $(UI_PROTO_SRCS)

$(PROTO_GEN)/%-client-protocol.h: $(PROTO_DIR)/%.xml
	@mkdir -p $(PROTO_GEN)
	$(WAYLAND_SCANNER) client-header $< $@

$(PROTO_GEN)/%-protocol.c: $(PROTO_DIR)/%.xml $(PROTO_HDRS)
	@mkdir -p $(PROTO_GEN)
	$(WAYLAND_SCANNER) private-code $< $@

$(UI_PROTO_DIR)/%-client-protocol.h: $(PROTO_GEN)/%-client-protocol.h
	@mkdir -p $(UI_PROTO_DIR)
	cp -f $< $@

$(UI_PROTO_DIR)/%-protocol.c: $(PROTO_GEN)/%-protocol.c
	@mkdir -p $(UI_PROTO_DIR)
	cp -f $< $@

$(TARGET): workspace.blood package.lock protos $(BLOOD_SRCS)
	@mkdir -p bin
	$(BLOOD) build kitsu.main -o $@
	@chmod 755 $@
	@echo "[BUILD] Binario unificado Blood listo: $@"

$(SYMLINK_WIDGET): $(TARGET)
	@ln -sf kitsu $@
	@echo "[BUILD] Enlace Wayland listo: $@ -> kitsu"

check: check-deps protos
	$(BLOOD) check

test: check-deps protos $(TARGET) $(SYMLINK_WIDGET)
	@echo "[TEST] Ejecutando blood check y blood test..."
	$(BLOOD) check
	$(BLOOD) test
	@echo "[TEST] Verificando sintaxis Shell con bash -n..."
	@set -e; for s in run.sh install.sh bin/kitsu-power bin/kitsu-avatar bin/qwen-widget bin/qwen-power bin/qwen-avatar scripts/*.sh packaging/macos/build_dmg.sh; do \
		if [ -f "$$s" ] && head -n 1 "$$s" | grep -qE 'bash|sh'; then \
			bash -n "$$s"; \
		fi; \
	done
	@echo "[TEST] Verificando invariantes (cero texto de espera, cero emojis)..."
	@if grep -rn -i 'pensando' pkg/ app/ 2>/dev/null; then \
		echo "[FAIL] Texto prohibido encontrado en pkg/ o app/"; \
		exit 1; \
	fi
	@python3 -c 'import pathlib, re, sys; rx=re.compile("[\U0001F300-\U0001F9FF\U0001FA00-\U0001FAFF\U00002600-\U000027BF\U0001F1E6-\U0001F1FF]+"); errs=[f"{p}:{i}" for d in ("pkg","app") for p in pathlib.Path(d).rglob("*") if p.is_file() and p.suffix in {".blood",".c",".h"} for i,l in enumerate(p.read_text(encoding="utf-8",errors="ignore").splitlines(),1) if rx.search(l)]; sys.exit("Emojis encontrados: "+", ".join(errs)) if errs else print("[OK] Cero emojis en pkg/ y app/")'
	@if grep -q '"version": 2' assets/states/anim.json 2>/dev/null; then \
		echo "[TEST] Verificando sprites recortados v4 (sin bordes transparentes, escala relativa)..."; \
		./$(TARGET) sprites-process --verify assets/states; \
	else \
		echo "[TEST] INFO: assets/states/anim.json aun es v3; omitiendo sprites-verify hasta procesar pack Flow v4."; \
	fi
	@echo "[TEST] Todas las pruebas pasaron correctamente."

verify-sprites: $(TARGET)
	./$(TARGET) sprites-process --verify assets/states

clean:
	rm -rf $(PROTO_GEN) $(UI_PROTO_DIR) $(TARGET) $(SYMLINK_WIDGET) build/obj

distclean: clean
	rm -rf dist build/lua

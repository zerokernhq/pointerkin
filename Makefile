CC ?= cc
WIN_CC ?= x86_64-w64-mingw32-gcc
WASM_CC ?= $(shell command -v clang-18 || command -v clang)
CFLAGS ?= -O2
FLAGS = -Icore -std=c11 -Wall -Wextra -Werror -fno-math-errno $(CFLAGS)
CORE = core/kin.c core/art.c core/sound.c
ENGINE = $(CORE) core/kin.h
EXPORTS = kin_sound kin_roll_sign kin_pet kin_play kin_tick kin_x kin_y kin_action kin_delay kin_phase kin_time kin_facing kin_look kin_duration kin_render kin_preview

.PHONY: all linux windows macos web test serve
all: linux web
linux: build/pointerkin
windows: build/pointerkin.exe
macos: build/Pointerkin.app/Contents/MacOS/Pointerkin
web: web/kin.wasm web/model.bundle.js

web/model.bundle.js: web/model.js package.json pnpm-lock.yaml
	pnpm run build

build:
	mkdir -p $@

build/pointerkin: $(ENGINE) desktop/linux.c | build
	$(CC) $(FLAGS) $(CORE) desktop/linux.c -o $@ \
		$$(pkg-config --cflags --libs x11 xext xi xft xrandr) -lm -pthread -ldl -s

build/pointerkin.exe: $(ENGINE) desktop/windows.c | build
	$(WIN_CC) $(FLAGS) $(CORE) desktop/windows.c -o $@ \
		-mwindows -lgdi32 -lwinmm -lshell32 -luser32 -s -Wl,--no-insert-timestamp

build/Pointerkin.app/Contents/MacOS/Pointerkin: $(ENGINE) desktop/macos.m desktop/Info.plist | build
	mkdir -p $(@D)
	cp desktop/Info.plist build/Pointerkin.app/Contents/
	$(CC) $(FLAGS) -fobjc-arc -mmacosx-version-min=11.0 -arch arm64 -arch x86_64 $(CORE) desktop/macos.m -o $@ -framework Cocoa -framework CoreGraphics

web/kin.wasm: $(ENGINE)
	$(WASM_CC) $(FLAGS) --target=wasm32 -ffreestanding -nostdlib -Oz $(CORE) \
		-Wl,--no-entry -Wl,--strip-all -Wl,--export-memory $(addprefix -Wl$(comma)--export=,$(EXPORTS)) -o $@

comma := ,
serve: web
	python3 -m http.server 8080 --bind 127.0.0.1 --directory web

test: build/behavior build/render
	./build/behavior
	./build/render

build/%: tests/%.c $(ENGINE) | build
	$(CC) $(FLAGS) $(CORE) $< -lm -o $@

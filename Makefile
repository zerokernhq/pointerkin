CC ?= cc
WIN_CC ?= x86_64-w64-mingw32-gcc
WINDRES ?= x86_64-w64-mingw32-windres
WASM_CC ?= $(shell command -v clang-18 || command -v clang)
CFLAGS ?= -O2
FLAGS = -Icore -std=c11 -Wall -Wextra -Werror -fno-math-errno $(CFLAGS)
CORE = core/kin.c core/art.c core/sound.c
ENGINE = $(CORE) core/kin.h
EXPORTS = kin_sound kin_roll_sign kin_pet kin_play kin_tick kin_x kin_y kin_action kin_delay kin_phase kin_time kin_facing kin_look kin_frames kin_duration kin_render kin_preview

.PHONY: all linux windows macos dmg web site test test-macos serve
all: linux web
linux: build/pointerkin
windows: build/pointerkin.exe
macos: build/Pointerkin.app/Contents/MacOS/Pointerkin
web: web/kin.wasm

# Both hosts serve the same static files. Only the optional counter needs a function.
site: web
	mkdir -p dist/public dist/api
	python3 tools/serve.py --snapshot "$(TAG)" > dist/release.json
	mv dist/release.json dist/public/release.json
	cp $(shell git ls-files web/) web/kin.wasm dist/public/
	cp api/downloads.mjs dist/api/

build:
	mkdir -p $@

# The X11 icon contains width, height and ARGB pixels as big-endian cardinals.
build/icon.inc: desktop/pointerkin.argb | build
	od -An -v --endian=big -tu4 $< | awk '{for (i=1; i<=NF; i++) printf "%s,", $$i; print ""}' > $@

build/pointerkin: $(ENGINE) desktop/linux.c build/icon.inc | build
	$(CC) $(FLAGS) -Ibuild $(CORE) desktop/linux.c -o $@ \
		$$(pkg-config --cflags --libs x11 xext xi xft xrandr xfixes fontconfig) -lm -pthread -ldl -s

build/icon.o: desktop/windows.rc desktop/pointerkin.ico | build
	$(WINDRES) $< -O coff -o $@

build/pointerkin.exe: $(ENGINE) desktop/windows.c build/icon.o | build
	$(WIN_CC) $(FLAGS) $(CORE) desktop/windows.c build/icon.o -o $@ \
		-mwindows -lgdi32 -lwinmm -lshell32 -luser32 -s -Wl,--no-insert-timestamp

build/Pointerkin.app/Contents/MacOS/Pointerkin: $(ENGINE) desktop/macos.m desktop/Info.plist desktop/Pointerkin.icns web/logo.png | build
	mkdir -p $(@D) build/Pointerkin.app/Contents/Resources
	cp desktop/Info.plist build/Pointerkin.app/Contents/
	cp desktop/Pointerkin.icns build/Pointerkin.app/Contents/Resources/
	cp web/logo.png build/Pointerkin.app/Contents/Resources/Pointerkin.png
	$(CC) $(FLAGS) -fobjc-arc -mmacosx-version-min=11.0 -arch arm64 -arch x86_64 $(CORE) desktop/macos.m -o $@ -framework Cocoa -framework CoreGraphics -framework CoreAudio

dmg: macos
	set -e; stage=$$(mktemp -d build/dmg.XXXXXX); \
	trap 'rm -rf "$$stage"' EXIT; \
	ditto build/Pointerkin.app "$$stage/Pointerkin.app"; \
	cp LICENSE "$$stage/"; \
	ln -s /Applications "$$stage/Applications"; \
	hdiutil create -srcfolder "$$stage" -volname Pointerkin -format UDZO -ov -o build/pointerkin-macos-universal.dmg
	hdiutil verify build/pointerkin-macos-universal.dmg
	cd build && shasum -a 256 pointerkin-macos-universal.dmg > SHA256SUMS

web/kin.wasm: $(ENGINE)
	$(WASM_CC) $(FLAGS) --target=wasm32 -ffreestanding -nostdlib -Oz $(CORE) \
		-Wl,--no-entry -Wl,--strip-all -Wl,--export-memory $(addprefix -Wl$(comma)--export=,$(EXPORTS)) -o $@

comma := ,
serve: web
	python3 tools/serve.py

test: build/behavior build/render
	./build/behavior
	./build/render

test-macos: macos
	$(CC) -fobjc-arc -Wall -Wextra -Werror tests/macos.m -framework Cocoa -framework CoreGraphics -o build/test-macos
	./build/test-macos

build/%: tests/%.c $(ENGINE) | build
	$(CC) $(FLAGS) $(CORE) $< -lm -o $@

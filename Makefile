CC ?= gcc
CFLAGS ?= -O2 -g -fstack-protector-strong
CFLAGS += -std=c11 -Wall -Wextra -Wno-misleading-indentation
X := $(shell pkg-config --cflags --libs x11 xext xrandr cairo-xlib pangocairo)
G := $(shell pkg-config --cflags --libs gtk+-3.0)
V := $(shell pkg-config --cflags --libs vte-2.91)
BINS := build/kanka-wm build/kanka-bar build/kanka-run build/kanka-files build/kanka-term build/kanka-settings build/kanka-shot
all: $(BINS)
build/kanka-wm: src/wm/wm.c src/common/ui.h | build
	$(CC) $(CFLAGS) -o $@ $< $(X)
build/kanka-bar: src/bar/bar.c src/common/ui.h | build
	$(CC) $(CFLAGS) -o $@ $< $(X) -lm
build/kanka-run: src/run/run.c src/run/pe.c src/run/pe.h src/apps/theme.h | build
	$(CC) $(CFLAGS) -o $@ src/run/run.c src/run/pe.c $(G)
build/kanka-files: src/apps/files.c src/apps/theme.h | build
	$(CC) $(CFLAGS) -o $@ $< $(G)  -lm
build/kanka-term: src/apps/term.c src/apps/theme.h | build
	$(CC) $(CFLAGS) -o $@ $< $(V)
build/kanka-settings: src/apps/settings.c src/apps/theme.h | build
	$(CC) $(CFLAGS) -o $@ $< $(G)  -lm
build/kanka-shot: src/apps/shot.c | build
	$(CC) $(CFLAGS) -o $@ $< $(G)
build:
	mkdir -p build
install: all
	install -Dm755 -t $(DESTDIR)/usr/bin $(BINS)
check: all
	python3 tests/test_wm.py && python3 tests/test_run.py && python3 tests/test_apps.py
clean:
	rm -rf build
.PHONY: all install check clean

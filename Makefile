CC ?= gcc
CFLAGS ?= -O2 -g -fstack-protector-strong
CFLAGS += -std=c11 -Wall -Wextra -Wno-misleading-indentation
X := $(shell pkg-config --cflags --libs x11 xext xrandr cairo-xlib pangocairo gdk-pixbuf-2.0)
G := $(shell pkg-config --cflags --libs gtk+-3.0)
V := $(shell pkg-config --cflags --libs vte-2.91)
C := $(shell pkg-config --cflags --libs x11 xext xcomposite xdamage xfixes xrender)
BINS := build/krox-tone build/krox-power build/krox-comp build/krox-tasks build/krox-wm build/krox-bar build/krox-run build/krox-files build/krox-term build/krox-settings build/krox-shot build/krox-setup build/krox-box build/krox-do build/krox-splash build/krox-snapcopy build/krox-guard build/krox-gate build/krox-bench build/krox-edit build/krox-show build/krox-app build/krox-store build/krox-hw
SDKF := -std=gnu11 -O2 -Wall -Wextra -Wno-misleading-indentation -Wno-unused-function -ffreestanding -fno-stack-protector -fno-asynchronous-unwind-tables -fno-pic -fno-builtin -static -no-pie -nostdlib -Wl,-z,noseparate-code,-z,noexecstack,--build-id=none -s
APPS := sekme hesap
all: $(BINS) $(APPS:%=build/apps/%/app)
build/apps/%/app: sdk/%/app.c sdk/krox.h sdk/kxfont.h sdk/%/app.txt sdk/%/icon.svg | build
	mkdir -p $(@D); $(CC) $(SDKF) -o $@ $< -lgcc; cp sdk/$*/app.txt sdk/$*/icon.svg $(@D)/
build/krox-comp: src/comp/comp.c src/common/theme_data.h | build
	$(CC) $(CFLAGS) -o $@ $< $(C) -lxcb -ldl -lm
build/krox-tasks: src/apps/tasks.c src/apps/studio.h src/common/box.h src/common/guard.h src/apps/theme.h | build
	$(CC) $(CFLAGS) -o $@ $< $(G) -lm
build/krox-wm: src/wm/wm.c src/common/box.h src/common/guard.h src/common/ui.h src/common/theme_data.h | build
	$(CC) $(CFLAGS) -o $@ $< $(X) -lm
build/krox-bar: $(wildcard src/shell/*) src/common/box.h src/common/guard.h src/common/ui.h src/common/tr.h src/common/theme_data.h | build
	$(CC) $(CFLAGS) -o $@ src/shell/shell.c $(X) -lX11-xcb -lxcb -lXfixes -lm -lpthread
build/krox-run: src/run/run.c src/run/pe.c src/run/pe.h src/apps/theme.h | build
	$(CC) $(CFLAGS) -o $@ src/run/run.c src/run/pe.c $(G) -lX11
build/krox-files: src/apps/files.c src/common/box.h src/common/guard.h src/apps/theme.h | build
	$(CC) $(CFLAGS) -o $@ $< $(G)  -lm
build/krox-term: src/apps/term.c src/apps/theme.h | build
	$(CC) $(CFLAGS) -o $@ $< $(V)
build/krox-settings: src/apps/settings.c src/apps/pages.h src/apps/theme.h src/common/tr.h | build
	$(CC) $(CFLAGS) -o $@ $< $(G)  -lm
build/krox-setup: src/apps/setup.c src/apps/theme.h src/common/tr.h | build
	$(CC) $(CFLAGS) -o $@ $< $(G) -lm
build/krox-shot: src/apps/shot.c | build
	$(CC) $(CFLAGS) -o $@ $< $(G)
build/krox-do: src/tools/do.c src/common/theme_data.h | build
	$(CC) $(CFLAGS) -o $@ $< -lX11
build/krox-snapcopy: src/tools/snapcopy.c | build
	$(CC) $(CFLAGS) -o $@ $<
build/krox-hw: src/tools/hw.c | build
	$(CC) $(CFLAGS) -o $@ $< -lX11 -lXi
build/krox-bench: src/tools/bench.c | build
	$(CC) $(CFLAGS) -o $@ $< -lpthread
build/krox-edit: src/apps/edit.c src/apps/theme.h src/common/tr.h src/common/box.h src/common/guard.h | build
	$(CC) $(CFLAGS) -o $@ $< $(G) -lm
build/krox-show: src/apps/show.c src/apps/theme.h src/common/tr.h src/common/box.h src/common/guard.h | build
	$(CC) $(CFLAGS) -o $@ $< $(G) -lX11 -lXext -lm
build/krox-app: src/tools/app.c src/common/box.h src/common/guard.h src/common/tr.h | build
	$(CC) $(CFLAGS) -o $@ $<
build/krox-store: src/tools/store.c kernel/save.h | build
	$(CC) $(CFLAGS) -static -o $@ $< && strip $@
build/krox-splash: src/tools/splash.c | build
	$(CC) $(CFLAGS) -o $@ $< $(shell pkg-config --cflags --libs cairo) -lm
build/krox-box: src/box/box.c src/common/box.h src/common/guard.h src/common/tr.h | build
	$(CC) $(CFLAGS) -o $@ $< -ldl
build/krox-guard: src/guard/guard.c src/common/guard.h src/common/box.h src/common/tr.h | build
	$(CC) $(CFLAGS) -o $@ $<
build/krox-gate: src/guard/gate.c src/common/guard.h src/common/box.h | build
	$(CC) $(CFLAGS) -o $@ $<
build/krox-tone: src/tone.c | build
	$(CC) $(CFLAGS) -o $@ $< -ldl -lm
build/krox-power: src/power.c | build
	$(CC) $(CFLAGS) -o $@ $<
# our own kernel
KSRC := $(wildcard kernel/*.c)
KFLAGS := -std=gnu11 -O2 -Wall -Wextra -Wno-misleading-indentation -Wno-unused-function -ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fcf-protection=none -mindirect-branch=thunk-inline -fzero-call-used-regs=used-gpr -mno-red-zone -mgeneral-regs-only -mcmodel=kernel -fno-pic -fno-asynchronous-unwind-tables -fno-omit-frame-pointer
kernel: build/krox-kernel
build/krox-kernel: $(KSRC) kernel/boot.S kernel/k.h kernel/save.h kernel/font.h kernel/link.ld | build
	mkdir -p build/k && cd build/k && $(CC) $(KFLAGS) -c $(addprefix ../../,$(KSRC)) ../../kernel/boot.S
	ld -n -z noexecstack -T kernel/link.ld -o $@.elf build/k/*.o && strip -o $@ $@.elf
build:
	mkdir -p build
install: all
	install -Dm755 -t $(DESTDIR)/usr/bin $(BINS)
	ln -sf krox-do $(DESTDIR)/usr/bin/krox-say
	for a in $(APPS); do install -Dm755 build/apps/$$a/app $(DESTDIR)/usr/share/krox/apps/$$a/app; install -m644 build/apps/$$a/app.txt build/apps/$$a/icon.svg $(DESTDIR)/usr/share/krox/apps/$$a/; done
	install -Dm644 -t $(DESTDIR)/usr/share/krox/sdk sdk/krox.h sdk/kxfont.h sdk/README.md sdk/ABI.md; install -m755 sdk/build.sh $(DESTDIR)/usr/share/krox/sdk/; for a in $(APPS); do install -Dm644 -t $(DESTDIR)/usr/share/krox/sdk/$$a sdk/$$a/app.c sdk/$$a/app.txt sdk/$$a/icon.svg; done
check: all
	python3 tests/test_wm.py && python3 tests/test_run.py && python3 tests/test_apps.py
clean:
	rm -rf build
.PHONY: kernel all install check clean

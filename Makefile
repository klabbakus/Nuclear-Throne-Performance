CC ?= gcc
WINCC ?= x86_64-w64-mingw32-gcc
CFLAGS ?= -O3 -Wall -Wextra
COMMON = -fno-strict-aliasing
HEADERS = nt_combat.h nt_step.h nt_alarm.h nt_bloom.h nt_movement.h nt_variables.h nt_bbox.h nt_pairs.h nt_dense.h nt_spatial.h nt_grid_coords.h nt_grid_stats.h nt_node_order.h

.PHONY: all test bench
all: nt_fastcol.so version.dll nt_prof.so nt_fastcol_stats.so

nt_prof.so: nt_prof.c nt_grid_stats.h
	$(CC) $(CFLAGS) $(COMMON) -fPIC -shared -o $@.tmp nt_prof.c -lm -ldl -pthread
	mv -f $@.tmp $@

nt_fastcol_stats.so: nt_fastcol.c nt_resolver.h $(HEADERS)
	$(CC) $(CFLAGS) $(COMMON) -DNT_GRID_DIAGNOSTICS -fPIC -shared -o $@.tmp nt_fastcol.c -lm -ldl
	mv -f $@.tmp $@

nt_fastcol.so: nt_fastcol.c nt_resolver.h $(HEADERS)
	$(CC) $(CFLAGS) $(COMMON) -fPIC -shared -o $@.tmp nt_fastcol.c -lm -ldl
	mv -f $@.tmp $@

version.dll: nt_fastcol.c nt_resolver_win.h version_proxy.c version.def $(HEADERS)
	$(WINCC) $(CFLAGS) $(COMMON) -static-libgcc -shared -Wl,--no-insert-timestamp -o $@.tmp nt_fastcol.c version_proxy.c version.def -lm
	mv -f $@.tmp $@

# Separate opt-in Windows build. Never replace the staged performance DLL.
.PHONY: input-dll test-input
input-dll: input-test/version.dll
input-test/version.dll: nt_fastcol.c nt_mouse.h nt_resolver_win.h version_proxy.c version.def $(HEADERS)
	mkdir -p $(@D)
	$(WINCC) $(CFLAGS) $(COMMON) -DNT_MOUSE_TAPS -static-libgcc -shared -Wl,--no-insert-timestamp -o $@.tmp nt_fastcol.c version_proxy.c version.def -lm
	mv -f $@.tmp $@

.PHONY: package-windows
package-windows:
	$(MAKE) -B version.dll input-dll
	mkdir -p downloads/standard downloads/mouse-test
	cp version.dll downloads/standard/
	cp input-test/version.dll downloads/mouse-test/
	cd downloads && sha256sum standard/version.dll mouse-test/version.dll > SHA256SUMS

WINDOWS_SHA256 = 86b9e4208d472ef8e70113ab88bd9a4b58a0af9666076fac98be842aab3dcf98
test-input: input-dll
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	cp ../nuclear-throne-win/nuclearthrone.exe "$$tmp/game.exe"; \
	echo "$(WINDOWS_SHA256)  $$tmp/game.exe" | sha256sum --check; \
	$(CC) $(CFLAGS) $(COMMON) -UNDEBUG -D_WIN32 -D_WIN64 -DNT_MOUSE_TAPS \
		-isystem "$(WINE_HEADERS)" -ffunction-sections -fdata-sections -Wl,--gc-sections \
		tests/input.c -lm -o "$$tmp/test"; \
	"$$tmp/test" "$$tmp/game.exe"

test:
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	$(CC) $(CFLAGS) $(COMMON) -Wno-unused-parameter -UNDEBUG tests/regression.c -lm -ldl -o "$$tmp/test"; \
	"$$tmp/test" 2>"$$tmp/log" || { cat "$$tmp/log"; exit 1; }; \
	cat "$$tmp/log"; ! grep -q 'VERIFY MISMATCH' "$$tmp/log"
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	$(CC) $(CFLAGS) $(COMMON) -Wno-unused-parameter -DNT_GRID_DIAGNOSTICS -UNDEBUG tests/regression.c -lm -ldl -o "$$tmp/stats"; \
	"$$tmp/stats" 2>"$$tmp/log" || { cat "$$tmp/log"; exit 1; }; \
	cat "$$tmp/log"; ! grep -q 'VERIFY MISMATCH' "$$tmp/log"
	bash tests/launcher.sh
	python3 -B tests/desert.py

bench:
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	$(CC) $(CFLAGS) $(COMMON) -Wno-unused-parameter -UNDEBUG -I. tests/query_bench.c -lm -ldl -o "$$tmp/bench"; \
	echo "scalar_ns dense_list_ns pairs_ns scalar_hits entries pairs"; "$$tmp/bench"; \
	echo "unchanged_ns within_cell_ns cross_cell_ns"; "$$tmp/bench" --updates

# Both native fixtures exit before the game enters main.
NATIVE_SHA256 = 85eadc26d2b90afa950c2bb199eebf332517b6cbbe4414195e253a6185f95250
.PHONY: test-bbox
test-bbox:
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	cp ../nuclear-throne/nuclearthrone "$$tmp/nuclearthrone"; \
	echo "$(NATIVE_SHA256)  $$tmp/nuclearthrone" | sha256sum --check; \
	$(CC) $(CFLAGS) $(COMMON) -UNDEBUG -fPIC -shared tests/native_bbox.c -lm -ldl -o "$$tmp/bbox.so"; \
	env -u NT_FASTCOL_NO_BBOX LD_LIBRARY_PATH=../nuclear-throne/lib LD_PRELOAD="$$tmp/bbox.so" "$$tmp/nuclearthrone"

# Fixed test fixture addresses apply only to this native runner.
.PHONY: bench-combat
bench-combat:
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	cp ../nuclear-throne/nuclearthrone "$$tmp/nuclearthrone"; \
	echo "$(NATIVE_SHA256)  $$tmp/nuclearthrone" | sha256sum --check; \
	$(CC) $(CFLAGS) $(COMMON) -UNDEBUG -fPIC -shared tests/combat_bench.c -lm -ldl -o "$$tmp/events.so"; \
	env -u NT_FASTCOL_NO_REBUILD LD_LIBRARY_PATH=../nuclear-throne/lib LD_PRELOAD="$$tmp/events.so" "$$tmp/nuclearthrone" 2>"$$tmp/out0"; \
	cat "$$tmp/out0"; grep -q 'NoRebuild=0' "$$tmp/out0"; \
	NT_FASTCOL_NO_REBUILD=1 LD_LIBRARY_PATH=../nuclear-throne/lib LD_PRELOAD="$$tmp/events.so" "$$tmp/nuclearthrone" >/dev/null 2>"$$tmp/out1"; \
	grep -q 'NoRebuild=1' "$$tmp/out1"

.PHONY: bench-pairs
bench-pairs:
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	$(CC) $(CFLAGS) $(COMMON) -Wno-unused-parameter -UNDEBUG -I. tests/pair_bench.c -lm -ldl -o "$$tmp/pairs"; \
	echo "scenario trial ns_per_query pairs checksum_trial_0"; "$$tmp/pairs"

# Linux host only. Exercise the Windows code paths with Wine's headers, then
# cross-compile the real PE fixture. This target does not run the Windows loader.
WINE_HEADERS ?= /usr/include/wine/windows
.PHONY: test-win-logic
test-win-logic: version.dll
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	$(CC) $(CFLAGS) $(COMMON) -Wno-unused-parameter -UNDEBUG -D_WIN32 -D_WIN64 \
		-isystem "$(WINE_HEADERS)" -ffunction-sections -fdata-sections -Wl,--gc-sections \
		tests/regression.c -lm -o "$$tmp/logic"; \
	"$$tmp/logic" 2>"$$tmp/log" || { cat "$$tmp/log"; exit 1; }; \
	cat "$$tmp/log"; if grep -q 'VERIFY MISMATCH' "$$tmp/log"; then exit 1; fi; \
	$(WINCC) $(CFLAGS) $(COMMON) -Wno-unused-parameter -UNDEBUG -static-libgcc \
		tests/regression.c -lm -o "$$tmp/regression.exe"

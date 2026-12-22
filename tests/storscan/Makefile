# host tests for the storage scanner and the photo previews; the sources
# live in the frontend. SRC is derived from this Makefile's location
# (tests/storscan -> repo -> frontend src); override on the command line
# for another checkout:
#   make SRC=/path/to/frontend/src run
SRC ?= $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../../br2-external/package/x7-frontend/src)
# the repository of SRC: the Storage pages' scenarios live there (this
# directory is copied elsewhere by tests/run.sh)
REPO ?= $(abspath $(SRC)/../../../..)
CC ?= cc
WARN = -std=gnu11 -Wall -Wextra -Werror -g -I$(SRC)
SAN = -fsanitize=address,undefined -fno-omit-frame-pointer
CFLAGS = $(WARN) -O1 $(SAN)
LDFLAGS = $(SAN)
# the console's way: no sanitizers (x7-thumb's filter then kills, and its
# address space is limited)
PLAIN = $(WARN) -O2
THUMB_SRC = $(SRC)/thumb.c $(SRC)/thumb.h $(SRC)/x7thumb.c $(SRC)/stb_image.h

test_storscan: test_storscan.c $(SRC)/storscan.c $(SRC)/storscan.h
	$(CC) $(CFLAGS) -o $@ test_storscan.c $(SRC)/storscan.c $(LDFLAGS) \
		-Wl,--wrap=opendir,--wrap=readdir,--wrap=lstat,--wrap=unlink

# the decoder program with the test hooks, and the tests over it (the
# frontend's half, and x7thumb.c's decode linked in for the in-process
# checks); X7_THUMB_TEST: the hooks for a slow, a spinning and an
# escaping decoder
x7-thumb-san: $(THUMB_SRC)
	$(CC) $(CFLAGS) -DX7_THUMB_TEST -o $@ $(SRC)/x7thumb.c $(LDFLAGS)
x7-thumb-plain: $(THUMB_SRC)
	$(CC) $(PLAIN) -DX7_THUMB_TEST -o $@ $(SRC)/x7thumb.c
test_thumb: test_thumb.c $(THUMB_SRC)
	$(CC) $(CFLAGS) -DX7_THUMB_TEST -o $@ test_thumb.c $(SRC)/thumb.c \
		-DX7_THUMB_LIB $(SRC)/x7thumb.c $(LDFLAGS)
test_thumb_plain: test_thumb.c $(THUMB_SRC)
	$(CC) $(PLAIN) -DX7_THUMB_TEST -o $@ test_thumb.c $(SRC)/thumb.c \
		-DX7_THUMB_LIB $(SRC)/x7thumb.c

# the scanner and the previews, then the Storage pages over them (the
# frontend's test build)
run: unit scenario

# the valid pictures are decoded in this process: undefined behaviour
# there stops the test (in x7-thumb a broken file may only end it, which
# is what it is for). Then the console's build, and as root (where
# x7-thumb must become nobody, and the FAT alias test can mount a FAT
# image): with sudo when it asks no password, else said so
UBSAN = UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1
FIX = "$(CURDIR)/fixtures"
unit: test_storscan test_thumb test_thumb_plain x7-thumb-san x7-thumb-plain
	./test_storscan
	$(UBSAN) ./test_thumb $(FIX) "$(CURDIR)/x7-thumb-san"
	./test_thumb_plain $(FIX) "$(CURDIR)/x7-thumb-plain"
	@if [ "$$(id -u)" = 0 ]; then AS=; \
	elif sudo -n true 2>/dev/null; then AS="sudo -n"; \
	else echo "SKIP: the root runs (no passwordless sudo)"; exit 0; fi; \
	echo "== as root"; \
	$$AS env X7TEST_TMP="$${X7TEST_TMP:-/tmp}" \
		./test_thumb_plain $(FIX) "$(CURDIR)/x7-thumb-plain" && \
	$$AS env X7TEST_TMP="$${X7TEST_TMP:-/tmp}" ./test_storscan --fat

# every scenario runs, whatever the one before did; the result is all of
# them
SCENARIOS = reopen.sh gone.sh photos.sh child.sh grow.sh keep.sh
scenario:
	@rc=0; for s in $(SCENARIOS); do \
		if [ -f "$(REPO)/tests/storscan/$$s" ]; then \
			X7_SRC="$(SRC)" bash "$(REPO)/tests/storscan/$$s" || \
				{ echo "FAIL: $$s"; rc=1; }; \
		else \
			echo "FAIL: no $(REPO)/tests/storscan/$$s"; rc=1; \
		fi; \
	done; exit $$rc

clean:
	rm -f test_storscan test_thumb test_thumb_plain x7-thumb-san \
		x7-thumb-plain

.PHONY: run unit scenario clean

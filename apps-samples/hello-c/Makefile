# hello-c with the X7 Game SDK:
#   make SDK=/path/to/the/unpacked/sdk         builds bin/hello-c
#   make dist SDK=...                          the folder to copy to the card:
#                                              dist/hello-c, with the source
#                                              and the licences it must carry
SDK ?= $(HOME)/x7game-sdk
CC = $(SDK)/bin/mipsel-buildroot-linux-gnu-gcc
STRIP = $(SDK)/bin/mipsel-buildroot-linux-gnu-strip
# where the SDK keeps the console's headers, libraries and libx7ui's
# licences (the compiler knows it)
SYSROOT ?= $(shell $(CC) -print-sysroot)
CFLAGS = -O2 -Wall -Wextra
# linking libx7ui makes the app GPL-3.0-or-later and puts the Roboto and
# Noto Sans glyphs in it (SIL Open Font License 1.1): the SDK has the texts
LICENSES = $(SYSROOT)/usr/share/x7ui/licenses

bin/hello-c: main.c
	mkdir -p bin
	$(CC) $(CFLAGS) -o $@ main.c -lx7ui -lm
	$(STRIP) $@

dist: bin/hello-c
	rm -rf dist
	mkdir -p dist/hello-c/bin dist/hello-c/source dist/hello-c/LICENSES
	cp app.conf dist/hello-c/
	cp bin/hello-c dist/hello-c/bin/
	cp main.c Makefile dist/hello-c/source/
	cp $(LICENSES)/GPL-3.0.txt $(LICENSES)/OFL-Roboto.txt \
		$(LICENSES)/OFL-NotoSansSC.txt $(LICENSES)/OFL-NotoSansJP.txt \
		$(LICENSES)/OFL-NotoSansArabic.txt \
		$(LICENSES)/OFL-NotoSansThai.txt dist/hello-c/LICENSES/

clean:
	rm -rf bin dist

.PHONY: dist clean

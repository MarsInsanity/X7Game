# x7-tfdriver.so: TreeFrogUI's driver interface for the native ports
# (built by Buildroot with the target toolchain; tests/ports builds it too)
CFLAGS ?= -O2
# override: Buildroot passes CFLAGS on the command line, which would drop a
# plain += (these are added after its flags)
override CFLAGS += -Wall -Wextra -std=gnu11 -fPIC -fvisibility=hidden
PREFIX ?= /usr

all: x7-tfdriver.so

# libdl: dlopen of libasound (part of libc since glibc 2.34; harmless before)
x7-tfdriver.so: x7-tfdriver.c
	$(CC) $(CFLAGS) $(LDFLAGS) -shared -Wl,-soname,x7-tfdriver.so -Wl,-z,defs \
		-o $@ $< -lpthread -ldl

install: x7-tfdriver.so
	install -D -m 0755 x7-tfdriver.so $(DESTDIR)$(PREFIX)/lib/x7-tfdriver.so

clean:
	rm -f x7-tfdriver.so

.PHONY: all install clean

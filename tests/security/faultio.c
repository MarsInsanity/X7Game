/*
 * The tests' card that hiccups: run-tests.sh links security.c with
 * -Wl,--wrap=open, so the security file's opens can be made to fail, and are
 * counted.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <string.h>
#include <sys/types.h>

int fault_opens;	/* fail this many opens of SEC_FILE (EIO) */
int fault_reads;	/* open a folder instead: the read fails */
int opens;		/* opens of SEC_FILE so far: every save makes some */

int __real_open(const char *path, int flags, ...);
int __wrap_open(const char *path, int flags, ...)
{
	mode_t mode = 0;

	if (flags & O_CREAT) {
		va_list ap;

		va_start(ap, flags);
		mode = va_arg(ap, mode_t);
		va_end(ap);
	}
	if (!strcmp(path, SEC_FILE)) {
		opens++;
		if (fault_opens > 0) {
			fault_opens--;
			errno = EIO;
			return -1;
		}
		if (fault_reads > 0) {
			fault_reads--;
			return __real_open(".", O_RDONLY | O_CLOEXEC);
		}
	}
	return __real_open(path, flags, mode);
}

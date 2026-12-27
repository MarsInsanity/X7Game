/*
 * Host tests for security.c (PIN, child mode's lists, play time).
 * Compiled by run-tests.sh with SEC_FILE and SEC_USAGE_FILE pointed at a
 * scratch directory.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "security.h"
#include "x7emu.h"

#ifndef WORKDIR
#define WORKDIR "/tmp/x7sec/root"	/* where the run script points SEC_FILE */
#endif
#ifndef SEC_BOOT_STATE
#define SEC_BOOT_STATE WORKDIR "/boot.state"
#endif

/* the module's own test views */
int sec_test_writable(void);
unsigned long long sec_test_blocks(void);

extern int opens;		/* faultio.c */

static int fails;

#define CHECK(cond) do { \
	if (!(cond)) { \
		printf("FAIL line %d: %s\n", __LINE__, #cond); \
		fails++; \
	} \
} while (0)

#define CHECK_STR(a, b) do { \
	const char *a_ = (a), *b_ = (b); \
	if (!a_ || strcmp(a_, b_)) { \
		printf("FAIL line %d: \"%s\" != \"%s\"\n", __LINE__, \
		       a_ ? a_ : "(null)", b_); \
		fails++; \
	} \
} while (0)

static void write_text(const char *path, const char *text)
{
	FILE *f = fopen(path, "we");

	if (f) {
		fputs(text, f);
		fclose(f);
	}
}

static char *slurp(const char *path)
{
	static char buf[8192];
	FILE *f = fopen(path, "re");
	size_t n = 0;

	buf[0] = 0;
	if (!f)
		return buf;
	n = fread(buf, 1, sizeof(buf) - 1, f);
	fclose(f);
	buf[n] = 0;
	return buf;
}

static time_t mk(int y, int mo, int d, int h, int mi, int s)
{
	struct tm tm;

	memset(&tm, 0, sizeof(tm));
	tm.tm_year = y - 1900;
	tm.tm_mon = mo - 1;
	tm.tm_mday = d;
	tm.tm_hour = h;
	tm.tm_min = mi;
	tm.tm_sec = s;
	tm.tm_isdst = -1;
	return mktime(&tm);
}

static time_t NOON;		/* set in main */

static void fresh(void)
{
	unlink(SEC_FILE);
	unlink(SEC_USAGE_FILE);
	unlink(SEC_FILE ".tmp");
	unlink(SEC_USAGE_FILE ".tmp");
	sec_clock_override(NOON);
	CHECK(sec_init() == 0);
}

/* the temp file a write of SEC_FILE goes through: "<file>.tmp", not a dot
 * file (security.c's tmp_path()); fresh() removes it too */
static void sec_tmp(char *dst, size_t n)
{
	snprintf(dst, n, "%s.tmp", SEC_FILE);
}

/* A save that cannot be made: the temp file's name is a directory, so
 * write_whole()'s exclusive create fails (the same trick as
 * test_child_set_rollback). save_unblock() lets the writes through. */
static void save_block(void)
{
	char tmp[600];

	sec_tmp(tmp, sizeof(tmp));
	rmdir(tmp);
	unlink(tmp);
	CHECK(mkdir(tmp, 0700) == 0);
}

static void save_unblock(void)
{
	char tmp[600];

	sec_tmp(tmp, sizeof(tmp));
	CHECK(rmdir(tmp) == 0);
}

static void hex_of(const char *digits, const char *salt_hex, int iters,
		   char *out)
{
	unsigned char salt[16], hash[32];
	size_t i;

	for (i = 0; i < 16; i++) {
		unsigned int b;

		sscanf(salt_hex + i * 2, "%2x", &b);
		salt[i] = (unsigned char)b;
	}
	sec_pbkdf2_sha256(digits, strlen(digits), salt, 16, iters, hash, 32);
	for (i = 0; i < 32; i++)
		sprintf(out + i * 2, "%02x", hash[i]);
}

/* ------------------------------------------------------------- vectors */

static void test_sha256(void)
{
	static const struct {
		const char *msg;
		const char *hex;
	} v[] = {
		{ "", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855" },
		{ "abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" },
		{ "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
		  "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1" },
		{ "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmno"
		  "ijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu",
		  "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1" },
	};
	unsigned char out[32];
	char hex[65];
	size_t i, j;

	for (i = 0; i < sizeof(v) / sizeof(v[0]); i++) {
		sec_sha256(v[i].msg, strlen(v[i].msg), out);
		for (j = 0; j < 32; j++)
			sprintf(hex + j * 2, "%02x", out[j]);
		CHECK_STR(hex, v[i].hex);
	}
	/* one byte at a time is the same hash */
	{
		struct sec_sha256 s;

		sec_sha256_init(&s);
		for (j = 0; j < 3; j++)
			sec_sha256_update(&s, "abc" + j, 1);
		sec_sha256_final(&s, out);
		for (j = 0; j < 32; j++)
			sprintf(hex + j * 2, "%02x", out[j]);
		CHECK_STR(hex,
			  "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	}
}

static void test_hmac(void)
{
	unsigned char key[131], out[32];
	char hex[65];
	size_t j;

	sec_hmac_sha256("key", 3, "The quick brown fox jumps over the lazy dog",
			43, out);
	for (j = 0; j < 32; j++)
		sprintf(hex + j * 2, "%02x", out[j]);
	CHECK_STR(hex, "f7bc83f430538424b13298e6aa6fb143ef4d59a14946175997479dbc2d1a3cd8");

	sec_hmac_sha256("Jefe", 4, "what do ya want for nothing?", 28, out);
	for (j = 0; j < 32; j++)
		sprintf(hex + j * 2, "%02x", out[j]);
	CHECK_STR(hex, "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");

	memset(key, 0xaa, sizeof(key));
	sec_hmac_sha256(key, sizeof(key),
			"Test Using Larger Than Block-Size Key - Hash Key First",
			54, out);
	for (j = 0; j < 32; j++)
		sprintf(hex + j * 2, "%02x", out[j]);
	CHECK_STR(hex, "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
}

static void test_pbkdf2(void)
{
	unsigned char out[64];
	char hex[129];
	size_t j;

	/* RFC 7914's PBKDF2-HMAC-SHA256 vector */
	sec_pbkdf2_sha256("passwd", 6, "salt", 4, 1, out, 64);
	for (j = 0; j < 64; j++)
		sprintf(hex + j * 2, "%02x", out[j]);
	CHECK_STR(hex,
		  "55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc"
		  "49ca9cccf179b645991664b39d77ef317c71b845b1e30bd509112041d3a19783");

	sec_pbkdf2_sha256("password", 8, "salt", 4, 1, out, 32);
	for (j = 0; j < 32; j++)
		sprintf(hex + j * 2, "%02x", out[j]);
	CHECK_STR(hex, "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b");

	sec_pbkdf2_sha256("password", 8, "salt", 4, 4096, out, 32);
	for (j = 0; j < 32; j++)
		sprintf(hex + j * 2, "%02x", out[j]);
	CHECK_STR(hex, "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a");

	/* two blocks, and the count the console's own PIN uses */
	sec_pbkdf2_sha256("passwordPASSWORDpassword", 24,
			  "saltSALTsaltSALTsaltSALTsaltSALTsalt", 36, 4096,
			  out, 40);
	for (j = 0; j < 40; j++)
		sprintf(hex + j * 2, "%02x", out[j]);
	CHECK_STR(hex,
		  "348c89dbcbd32b2f32d814b8116e84cf2b17347ebc1800181c4e2a1fb8dd53e1"
		  "c635518c7dac47e9");

	{
		unsigned char salt[16];

		for (j = 0; j < 16; j++)
			salt[j] = (unsigned char)j;
		sec_pbkdf2_sha256("1234", 4, salt, 16, 20000, out, 32);
		for (j = 0; j < 32; j++)
			sprintf(hex + j * 2, "%02x", out[j]);
		CHECK_STR(hex, "dfada071ff247e6bec37736dbed1ba93a58af89aa081176a1a026cac038223be");
	}
}

/* the key pads are hashed once per PBKDF2, not once per iteration: N
 * iterations cost 2N + 2 compressions (the two keyed pad blocks, then
 * the inner and the outer pad per iteration); the naive per-call HMAC
 * would cost 4N */
static void test_pbkdf2_blocks(void)
{
	unsigned char out[32];
	unsigned long long before, after;

	before = sec_test_blocks();
	sec_pbkdf2_sha256("password", 8, "salt", 4, 1000, out, 32);
	after = sec_test_blocks();
	CHECK(after - before == 2002);
}

/* --------------------------------------------------------------- PIN */

static void test_pin(void)
{
	fresh();
	CHECK(!sec_pin_set());
	CHECK(sec_pin_len() == SEC_PIN_MIN);
	CHECK(sec_verify_pin("1234") == SEC_OK);	/* no PIN set */

	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_pin_set());
	CHECK(sec_pin_len() == 4);
	CHECK(sec_verify_pin("1234") == SEC_OK);
	CHECK(sec_verify_pin("1235") == SEC_WRONG);
	CHECK(sec_verify_pin("12") == SEC_BADARG);
	CHECK(sec_verify_pin("12a4") == SEC_BADARG);
	CHECK(sec_verify_pin("1234567") == SEC_BADARG);

	/* the file holds a hash, not the PIN: the hash line is a whole
	 * 64-hex digest, which the raw "1234" is not (a check for the digits
	 * anywhere would false-fail when a random salt happens to contain
	 * them) */
	CHECK(strstr(slurp(SEC_FILE), "pin_salt=") != NULL);
	CHECK(strstr(slurp(SEC_FILE), "pin_iters=20000") != NULL);
	{
		const char *f = slurp(SEC_FILE);
		const char *h = strstr(f, "pin_hash=");

		CHECK(h != NULL);
		if (h)
			CHECK(strspn(h + sizeof("pin_hash=") - 1,
				      "0123456789abcdef") == 64);
	}

	/* a restart reads it back */
	CHECK(sec_init() == 0);
	CHECK(sec_pin_set());
	CHECK(sec_pin_len() == 4);
	CHECK(sec_verify_pin("1234") == SEC_OK);

	/* six digits are fine too */
	CHECK(sec_set_pin("654321") == SEC_OK);
	CHECK(sec_pin_len() == 6);
	CHECK(sec_verify_pin("654321") == SEC_OK);
	CHECK(sec_verify_pin("6543210") == SEC_BADARG);

	/* remove: no lock any more, and child mode is gone with it */
	CHECK(sec_child_set(0) == SEC_OK);
	CHECK(sec_remove_pin() == SEC_OK);
	CHECK(!sec_pin_set());
	CHECK(!sec_child_on());
	CHECK(sec_verify_pin("1234") == SEC_OK);
	CHECK(sec_init() == 0);
	CHECK(!sec_pin_set());
}

/* a PIN stored by an older build with fewer rounds still verifies */
static void test_pin_iters_kept(void)
{
	char hash[65], text[512];

	fresh();
	hex_of("1973", "000102030405060708090a0b0c0d0e0f", 3000, hash);
	snprintf(text, sizeof(text),
		 "version=1\npin_len=4\npin_iters=3000\n"
		 "pin_salt=000102030405060708090a0b0c0d0e0f\n"
		 "pin_hash=%s\nchild=0\n", hash);
	write_text(SEC_FILE, text);
	CHECK(sec_init() == 0);
	CHECK(sec_pin_set());
	CHECK(sec_verify_pin("1973") == SEC_OK);
	CHECK(sec_verify_pin("1974") == SEC_WRONG);
}

/* the start-up lock as a setting of its own (docs/SECURITY.md 3.4, 4.2) */
static void test_boot_lock(void)
{
	char hash[65], text[512];
	const char *t;

	/* no PIN: no lock, and it cannot be turned on */
	fresh();
	CHECK(!sec_boot_lock());
	CHECK(sec_boot_lock_set(1) == -1);
	CHECK(!sec_boot_lock());

	/* an older file (a PIN, no boot_lock line): a PIN locks */
	hex_of("1973", "000102030405060708090a0b0c0d0e0f", 1, hash);
	snprintf(text, sizeof(text),
		 "version=1\npin_len=4\npin_iters=1\n"
		 "pin_salt=000102030405060708090a0b0c0d0e0f\n"
		 "pin_hash=%s\nchild=0\n", hash);
	write_text(SEC_FILE, text);
	CHECK(sec_init() == 0);
	CHECK(sec_boot_lock());
	/* ... and the next write says it */
	CHECK(sec_limit_set(30) == SEC_OK);
	CHECK(strstr(slurp(SEC_FILE), "\nboot_lock=1\n") != NULL);

	/* off keeps the PIN; a restart reads it; child mode still works */
	CHECK(sec_boot_lock_set(0) == SEC_OK);
	CHECK(!sec_boot_lock());
	CHECK(sec_pin_set());
	CHECK(sec_init() == 0);
	CHECK(!sec_boot_lock());
	CHECK(sec_pin_set());
	CHECK(sec_child_set(1) == SEC_OK);
	CHECK(sec_verify_pin("1973") == SEC_OK);	/* what leaves it */
	CHECK(sec_child_set(0) == SEC_OK);
	CHECK(!sec_boot_lock());
	/* a changed PIN keeps it off */
	CHECK(sec_set_pin("2468") == SEC_OK);
	CHECK(!sec_boot_lock());
	CHECK(sec_boot_lock_set(1) == SEC_OK);
	CHECK(sec_set_pin("1357") == SEC_OK);
	CHECK(sec_boot_lock());

	/* a first PIN: Set PIN (or sec_set_pin) locks the start-up; one made
	 * for child mode does not */
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_boot_lock());
	CHECK(strstr(slurp(SEC_FILE), "\nboot_lock=1\n") != NULL);
	fresh();
	CHECK(sec_set_pin_lock("1234", 0) == SEC_OK);
	CHECK(sec_pin_set());
	CHECK(!sec_boot_lock());
	CHECK(strstr(slurp(SEC_FILE), "\nboot_lock=0\n") != NULL);
	CHECK(sec_init() == 0);
	CHECK(!sec_boot_lock());

	/* Remove PIN: child mode and the lock go with it */
	CHECK(sec_boot_lock_set(1) == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	CHECK(sec_remove_pin() == SEC_OK);
	CHECK(!sec_pin_set());
	CHECK(!sec_child_on());
	CHECK(!sec_boot_lock());
	CHECK(sec_init() == 0);
	CHECK(!sec_child_on());
	CHECK(!sec_boot_lock());

	/* written with the scalars, before the lists (a truncated temp file
	 * keeps it) */
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_system_set("psx", 0) == SEC_OK);
	t = slurp(SEC_FILE);
	CHECK(strstr(t, "boot_lock=") != NULL &&
	      strstr(t, "block_sys=") != NULL &&
	      strstr(t, "boot_lock=") < strstr(t, "block_sys="));

	/* a file that cannot be read keeps the lock up, whatever it held */
	if (geteuid() != 0) {
		CHECK(sec_boot_lock_set(0) == SEC_OK);
		chmod(SEC_FILE, 0);
		CHECK(sec_init() == -1);
		CHECK(sec_boot_lock());
		chmod(SEC_FILE, 0600);
	}
}

/* a file that lost one half of the hash has no PIN to check: the lock screen
 * would compare against a zeroed salt. It is not "no PIN" either: unreadable */
static void test_pin_damaged(void)
{
	char hash[65], text[512];

	fresh();
	hex_of("1973", "000102030405060708090a0b0c0d0e0f", 1000, hash);
	snprintf(text, sizeof(text), "pin_iters=1000\npin_hash=%s\n", hash);
	write_text(SEC_FILE, text);
	CHECK(sec_init() == -1);
	CHECK(sec_unreadable());
	CHECK(sec_pin_set());
	CHECK(sec_boot_lock());
	CHECK(sec_verify_pin("1973") == SEC_WRONG);
}

/* sec_pin_len_known(): the file's pin_len was a length, or it was not (a
 * missing or damaged line leaves the shortest as a guess, and a prompt that
 * wants the PIN must then take any of 4..6 digits) */
static void test_pin_len_known(void)
{
	static const char *const lens[] = {
		"", "pin_len=\n", "pin_len=abc\n", "pin_len=3\n",
		"pin_len=7\n", "pin_len=-6\n", "pin_len=99999999999999999\n",
	};
	char hash[65], text[900];
	size_t i;

	fresh();
	CHECK(!sec_pin_len_known());		/* no PIN */
	CHECK(sec_set_pin("123456") == SEC_OK);
	CHECK(sec_pin_len_known());
	CHECK(sec_pin_len() == 6);
	CHECK(sec_init() == 0);			/* read back from the file */
	CHECK(sec_pin_len_known());
	CHECK(sec_pin_len() == 6);
	CHECK(sec_remove_pin() == SEC_OK);
	CHECK(!sec_pin_len_known());

	hex_of("123456", "000102030405060708090a0b0c0d0e0f", 1000, hash);
	for (i = 0; i < sizeof(lens) / sizeof(lens[0]); i++) {
		snprintf(text, sizeof(text),
			 "version=1\n%spin_iters=1000\n"
			 "pin_salt=000102030405060708090a0b0c0d0e0f\n"
			 "pin_hash=%s\n", lens[i], hash);
		write_text(SEC_FILE, text);
		CHECK(sec_init() == 0);
		CHECK(sec_pin_set());
		CHECK(!sec_pin_len_known());	/* not said */
		CHECK(sec_pin_len() == SEC_PIN_MIN);	/* only the shortest */
		/* and the six digits still check */
		CHECK(sec_verify_pin("123456") == SEC_OK);
		CHECK(sec_verify_pin("1234") == SEC_WRONG);
	}
	/* a good line is known: 4, 5, 6 */
	for (i = 4; i <= 6; i++) {
		snprintf(text, sizeof(text),
			 "version=1\npin_len=%zu\npin_iters=1000\n"
			 "pin_salt=000102030405060708090a0b0c0d0e0f\n"
			 "pin_hash=%s\n", i, hash);
		write_text(SEC_FILE, text);
		CHECK(sec_init() == 0);
		CHECK(sec_pin_len_known());
		CHECK(sec_pin_len() == (int)i);
	}
	/* a failed change of the PIN gives the old state back, length too */
	snprintf(text, sizeof(text),
		 "version=1\npin_iters=1000\n"
		 "pin_salt=000102030405060708090a0b0c0d0e0f\n"
		 "pin_hash=%s\n", hash);
	write_text(SEC_FILE, text);
	CHECK(sec_init() == 0);
	CHECK(!sec_pin_len_known());
	CHECK(sec_verify_pin("123456") == SEC_OK);	/* writes allowed */
	save_block();
	CHECK(sec_set_pin("1111") == SEC_IO);
	save_unblock();
	CHECK(!sec_pin_len_known());
	CHECK(sec_pin_len() == SEC_PIN_MIN);
	CHECK(sec_set_pin("1111") == SEC_OK);
	CHECK(sec_pin_len_known());
}

/* sec_tries_saved(): a wrong try can be written, or it cannot (a damaged
 * file: the guess is not written over it) */
static void test_tries_saved(void)
{
	char *src, text[2048];
	FILE *f;

	fresh();
	CHECK(sec_tries_saved());
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_tries_saved());
	CHECK(sec_init() == 0);
	CHECK(sec_tries_saved());
	/* a NUL in the security file: read as damaged */
	snprintf(text, sizeof(text), "%s", slurp(SEC_FILE));
	src = text;
	f = fopen(SEC_FILE, "ab");
	CHECK(f != NULL);
	if (f) {
		fwrite("\0z\n", 1, 3, f);
		fclose(f);
	}
	(void)src;
	CHECK(sec_init() == -1);
	CHECK(sec_pin_set());
	CHECK(!sec_tries_saved());
	/* a wrong try is only in memory ... */
	CHECK(sec_verify_pin("0000") == SEC_WRONG);
	CHECK(!sec_tries_saved());
	/* ... and the right PIN makes the writes go again */
	CHECK(sec_verify_pin("1234") == SEC_OK);
	CHECK(sec_tries_saved());

	/* the playtime file damaged: the same */
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	write_text(SEC_USAGE_FILE, "played_s=5\n");
	CHECK(sec_init() == 0);
	CHECK(sec_tries_saved());
	f = fopen(SEC_USAGE_FILE, "ab");
	CHECK(f != NULL);
	if (f) {
		fwrite("\0z\n", 1, 3, f);
		fclose(f);
	}
	CHECK(sec_init() == -1);
	CHECK(sec_tries_saved());	/* that is the other file */
	CHECK(sec_verify_pin("0000") == SEC_WRONG);
	CHECK(strstr(slurp(SEC_FILE), "fail=1\n") != NULL);
	/* /boot that did not mount */
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	write_text(SEC_BOOT_STATE, "mount-failed\n");
	CHECK(sec_init() == -1);
	CHECK(!sec_tries_saved());
	write_text(SEC_BOOT_STATE, "ok\n");
	CHECK(sec_init() == 0);
	CHECK(sec_tries_saved());

	/* a start that could write, and a save that fails later (the card
	 * went read-only, or is full): the wrong try is in memory only, and
	 * a program that starts again would have the tries back */
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_init() == 0);
	CHECK(sec_tries_saved());
	save_block();
	CHECK(sec_verify_pin("0000") == SEC_WRONG);
	CHECK(!sec_tries_saved());
	CHECK(sec_tries_left() == 4);	/* memory is ahead of the card */
	CHECK(sec_verify_pin("1111") == SEC_WRONG);
	CHECK(!sec_tries_saved());
	CHECK(sec_tries_left() == 3);
	/* the card is as it was: a start that reads it has all the tries */
	save_unblock();
	CHECK(sec_init() == 0);
	CHECK(sec_tries_saved());
	CHECK(sec_tries_left() == 5);
	/* the card back: the next wrong try is written, and it is saved */
	save_block();
	CHECK(sec_verify_pin("0000") == SEC_WRONG);
	CHECK(!sec_tries_saved());
	save_unblock();
	CHECK(sec_verify_pin("1111") == SEC_WRONG);
	CHECK(sec_tries_saved());
	CHECK(sec_tries_left() == 3);	/* both are on the card now */
	CHECK(sec_init() == 0);
	CHECK(sec_tries_left() == 3);
	/* the right PIN while the card still does not take it: the PIN is
	 * right, and the count is reset in memory */
	save_block();
	CHECK(sec_verify_pin("0000") == SEC_WRONG);
	CHECK(!sec_tries_saved());
	CHECK(sec_verify_pin("1234") == SEC_OK);
	CHECK(sec_tries_left() == 5);
	save_unblock();
}

/* a pin_salt or pin_hash line that is there but does not decode is a
 * damaged file, not "no PIN": nothing can check a PIN against half a pair,
 * so the file counts as unreadable (the lock stays up and says how to get
 * out) and nothing is written over it (M2) */
static void test_pin_line_damaged(void)
{
	char hash[65], text[700];

	fresh();
	hex_of("1973", "000102030405060708090a0b0c0d0e0f", 1000, hash);
	/* one bad salt digit */
	snprintf(text, sizeof(text),
		 "version=1\npin_iters=1000\n"
		 "pin_salt=000102030405060708090a0b0c0d0e0g\n"
		 "pin_hash=%s\nchild=1\n", hash);
	write_text(SEC_FILE, text);
	CHECK(sec_init() == -1);	/* damaged: said, not silently no PIN */
	CHECK(sec_unreadable());
	CHECK(sec_pin_set());
	CHECK(sec_boot_lock());
	CHECK(!sec_test_writable());
	CHECK(sec_limit_set(10) == SEC_IO);	/* the file is not written over */
	CHECK(sec_set_pin("1234") == SEC_IO);
	/* the other half: a good salt, a hash that does not decode */
	snprintf(text, sizeof(text),
		 "version=1\npin_iters=1000\n"
		 "pin_salt=000102030405060708090a0b0c0d0e0f\n"
		 "pin_hash=%s\n", hash);
	text[strlen(text) - 1] = 'x';
	write_text(SEC_FILE, text);
	CHECK(sec_init() == -1);
	CHECK(sec_unreadable());
	CHECK(!sec_test_writable());
	/* a pair that decodes is not damaged */
	snprintf(text, sizeof(text),
		 "version=1\npin_len=4\npin_iters=1000\n"
		 "pin_salt=000102030405060708090a0b0c0d0e0f\n"
		 "pin_hash=%s\n", hash);
	write_text(SEC_FILE, text);
	CHECK(sec_init() == 0);
	CHECK(sec_pin_set());
	CHECK(sec_verify_pin("1973") == SEC_OK);
}

/* pin_iters past the cap: the line counts as damaged, not as a setting —
 * the default rounds stand, the PIN is salvaged, and sec_init says so */
static void test_pin_iters_capped(void)
{
	char hash[65], text[512];

	fresh();
	hex_of("1973", "000102030405060708090a0b0c0d0e0f", SEC_KDF_ITERS,
	       hash);
	snprintf(text, sizeof(text),
		 "version=1\npin_len=4\npin_iters=400000\n"
		 "pin_salt=000102030405060708090a0b0c0d0e0f\n"
		 "pin_hash=%s\nchild=1\n", hash);
	write_text(SEC_FILE, text);
	CHECK(sec_init() == -1);
	CHECK(sec_pin_set());
	CHECK(sec_child_on());
	/* the salvaged rounds are the default, so the PIN still verifies */
	CHECK(sec_verify_pin("1973") == SEC_OK);
	/* and a write puts the default on the card */
	CHECK(sec_limit_set(10) == SEC_OK);
	CHECK(strstr(slurp(SEC_FILE), "pin_iters=20000") != NULL);
}

static void test_attempts(void)
{
	int i;

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_tries_left() == 5);
	for (i = 0; i < 4; i++) {
		CHECK(sec_verify_pin("0000") == SEC_WRONG);
		CHECK(sec_tries_left() == 5 - (i + 1));
	}
	CHECK(sec_verify_pin("0000") == SEC_WAIT);
	CHECK(sec_wait_s() == 30);
	CHECK(sec_tries_left() == 0);
	/* even the right PIN waits */
	CHECK(sec_verify_pin("1234") == SEC_WAIT);

	/* 31 s later: one more try (which starts the next cool-down at once,
	 * so it is reported as a wait), and the tries after it are refused
	 * without being counted */
	sec_clock_override(NOON + 31);
	CHECK(sec_wait_s() == 0);
	CHECK(sec_tries_left() == 1);	/* the one try taken, not "0" */
	CHECK(sec_verify_pin("0000") == SEC_WAIT);
	CHECK(sec_wait_s() == 60);
	CHECK(sec_tries_left() == 0);
	CHECK(sec_verify_pin("0000") == SEC_WAIT);
	CHECK(sec_wait_s() == 60);

	/* the wait is a wall time, so a restart does not skip it */
	CHECK(sec_init() == 0);
	CHECK(sec_wait_s() == 60);

	/* once it has passed, the right PIN clears every count */
	sec_clock_override(NOON + 31 + 60);
	CHECK(sec_wait_s() == 0);
	CHECK(sec_verify_pin("1234") == SEC_OK);
	CHECK(sec_tries_left() == 5);
	CHECK(sec_wait_s() == 0);
	CHECK(strstr(slurp(SEC_FILE), "fail=0") != NULL);

	/* without a clock the wait is this run's only, as documented: a
	 * restart clears the wait, but the tries are on the card - the
	 * count is not given back (one try, which waits again, a level
	 * higher) */
	sec_clock_override(1000000);	/* 1970 */
	CHECK(sec_init() == 0);
	CHECK(sec_set_pin("1234") == SEC_OK);
	for (i = 0; i < 5; i++)
		CHECK(sec_verify_pin("0000") ==
		      (i < 4 ? SEC_WRONG : SEC_WAIT));
	CHECK(sec_wait_s() == 30);
	CHECK(sec_init() == 0);
	CHECK(sec_wait_s() == 0);
	CHECK(sec_tries_left() == 1);
	CHECK(sec_verify_pin("0000") == SEC_WAIT);
	CHECK(sec_wait_s() == 60);
}

/* the file as another process leaves it: the failure lines set */
static void other_process_fail(int total, long long until)
{
	char *src = slurp(SEC_FILE), text[4096], line[256];
	char *p, *e;

	text[0] = 0;
	for (p = src; p && *p; p = e) {
		e = strchr(p, '\n');
		if (e)
			*e++ = 0;
		if (!strncmp(p, "fail=", 5) || !strncmp(p, "fail_until=", 11))
			continue;
		snprintf(line, sizeof(line), "%s\n", p);
		strncat(text, line, sizeof(text) - strlen(text) - 1);
	}
	snprintf(line, sizeof(line), "fail=%d\nfail_until=%lld\n", total,
		 until);
	strncat(text, line, sizeof(text) - strlen(text) - 1);
	write_text(SEC_FILE, text);
}

/* the File Manager starts and quits again and again: its tries are the
 * card's, and a new start does not give five more (B2) */
static void test_attempts_relaunch(void)
{
	int i;

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	for (i = 0; i < 4; i++)
		CHECK(sec_verify_pin("0000") == SEC_WRONG);
	CHECK(sec_tries_left() == 1);
	/* quit and start again */
	CHECK(sec_init() == 0);
	CHECK(sec_tries_left() == 1);		/* the saved count shows */
	CHECK(sec_wait_s() == 0);
	CHECK(sec_verify_pin("0000") == SEC_WAIT);	/* the fifth waits */
	CHECK(sec_wait_s() == 30);
	/* and again: the wait is the card's */
	CHECK(sec_init() == 0);
	CHECK(sec_wait_s() == 30);
	CHECK(sec_verify_pin("1234") == SEC_WAIT);
	/* one start per try, as a program that quits after each: three
	 * tries with five starts' worth of waiting never get past the
	 * cool-down's level */
	sec_clock_override(NOON + 31);
	CHECK(sec_init() == 0);
	CHECK(sec_tries_left() == 1);
	CHECK(sec_verify_pin("0000") == SEC_WAIT);
	CHECK(sec_wait_s() == 60);		/* the next level, not 30 */
	/* a right PIN, once the wait is over, clears it for every start */
	sec_clock_override(NOON + 31 + 61);
	CHECK(sec_init() == 0);
	CHECK(sec_verify_pin("1234") == SEC_OK);
	CHECK(sec_init() == 0);
	CHECK(sec_tries_left() == 5);
	CHECK(strstr(slurp(SEC_FILE), "fail=0") != NULL);

	/* an older file has the same lines: its count is the count */
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	other_process_fail(3, 0);
	CHECK(sec_init() == 0);
	CHECK(sec_tries_left() == 2);
	/* a file without any failure line is a clean start */
	{
		char *src = slurp(SEC_FILE), text[4096], line[256];
		char *p, *e;

		text[0] = 0;
		for (p = src; p && *p; p = e) {
			e = strchr(p, '\n');
			if (e)
				*e++ = 0;
			if (!strncmp(p, "fail", 4))
				continue;
			snprintf(line, sizeof(line), "%s\n", p);
			strncat(text, line, sizeof(text) - strlen(text) - 1);
		}
		write_text(SEC_FILE, text);
	}
	CHECK(sec_init() == 0);
	CHECK(sec_tries_left() == 5);
}

/* the frontend stays alive under the File Manager: the File Manager's
 * tries are on the card, and the frontend neither loses them in its own
 * next save nor ignores them when it checks a PIN (M1, B2) */
static void test_attempts_two_programs(void)
{
	int i;

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_verify_pin("0000") == SEC_WRONG);	/* the frontend: one */
	other_process_fail(4, 0);	/* the File Manager adds three */
	/* the frontend's next save keeps them */
	CHECK(sec_limit_set(30) == SEC_OK);
	CHECK(strstr(slurp(SEC_FILE), "fail=4\n") != NULL);
	CHECK(sec_tries_left() == 1);
	/* the frontend's try is the fifth, over both */
	CHECK(sec_verify_pin("0000") == SEC_WAIT);
	CHECK(sec_wait_s() == 30);
	CHECK(strstr(slurp(SEC_FILE), "fail=5\n") != NULL);

	/* a wait the File Manager started stops the frontend's checks, the
	 * right PIN too */
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	other_process_fail(5, (long long)NOON + 60);
	CHECK(sec_verify_pin("1234") == SEC_WAIT);
	CHECK(sec_wait_s() == 60);
	/* sec_refresh_fail() is what shows it after the app has ended */
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_wait_s() == 0);
	CHECK(sec_tries_left() == 5);
	other_process_fail(3, 0);
	CHECK(sec_tries_left() == 5);		/* not read yet */
	sec_refresh_fail();
	CHECK(sec_tries_left() == 2);
	other_process_fail(5, (long long)NOON + 45);
	sec_refresh_fail();
	CHECK(sec_wait_s() == 45);
	CHECK(sec_tries_left() == 0);

	/* the right PIN in the File Manager clears the frontend's count: a
	 * save of the frontend's must not bring the old count back */
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	for (i = 0; i < 3; i++)
		CHECK(sec_verify_pin("0000") == SEC_WRONG);
	other_process_fail(0, 0);
	CHECK(sec_limit_set(60) == SEC_OK);
	CHECK(strstr(slurp(SEC_FILE), "fail=0\n") != NULL);
	CHECK(sec_tries_left() == 5);

	/* a wrong try that could not be written is not lost to the card's
	 * smaller count */
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	save_block();
	CHECK(sec_verify_pin("0000") == SEC_WRONG);
	CHECK(sec_verify_pin("0000") == SEC_WRONG);
	save_unblock();
	sec_refresh_fail();
	CHECK(sec_tries_left() == 3);	/* two, though the card said none */
	CHECK(sec_verify_pin("0000") == SEC_WRONG);
	CHECK(strstr(slurp(SEC_FILE), "fail=3\n") != NULL);

	/* a changed PIN starts the count over, whatever the card said */
	other_process_fail(4, 0);
	CHECK(sec_set_pin("4321") == SEC_OK);
	CHECK(strstr(slurp(SEC_FILE), "fail=0\n") != NULL);
	CHECK(sec_tries_left() == 5);
}

/* ---------------------------------------------------------- filters */

static void test_block_mode(void)
{
	fresh();
	CHECK(sec_system_visible("nes"));
	CHECK(sec_game_visible("nes", "Mario.nes"));
	CHECK(sec_app_visible("retroarch"));
	CHECK(sec_settings_allowed());
	CHECK(sec_native_menu_allowed());

	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	CHECK(sec_child_on());
	CHECK(!sec_settings_allowed());
	CHECK(!sec_native_menu_allowed());
	CHECK(sec_mode() == SEC_MODE_BLOCK);

	/* nothing blocked: all of it shows, except the two built-in
	 * emulators, which are never available in child mode whatever the
	 * lists say (the owner's decision) */
	CHECK(sec_system_visible("nes"));
	CHECK(sec_game_visible("nes", "Mario.nes"));
	CHECK(!sec_app_visible("retroarch"));
	CHECK(!sec_app_visible("pcsx4all"));
	CHECK(sec_app_visible("mupen64"));

	/* an app the parent hides in child mode: the list is what the
	 * switch says, the refusal is the decision */
	CHECK(sec_app_set("mupen64", 0) == SEC_OK);
	CHECK(!sec_app_rule("mupen64"));
	CHECK(!sec_app_visible("mupen64"));
	CHECK(sec_app_set("mupen64", 1) == SEC_OK);
	CHECK(sec_app_visible("mupen64"));
	CHECK(sec_app_set("retroarch", 0) == SEC_OK);
	CHECK(!sec_app_rule("retroarch"));	/* the list took it */
	CHECK(!sec_app_visible("retroarch"));	/* never visible anyway */
	CHECK(sec_list_count(SEC_LIST_APP) == 1);
	CHECK_STR(sec_list_item(SEC_LIST_APP, 0), "retroarch");

	/* a blocked system hides its games with it */
	CHECK(sec_system_set("nes", 0) == SEC_OK);
	CHECK(!sec_system_rule("nes"));
	CHECK(!sec_system_visible("nes"));
	CHECK(!sec_game_visible("nes", "Mario.nes"));
	CHECK(sec_system_visible("snes"));
	CHECK(sec_system_set("nes", 1) == SEC_OK);
	CHECK(sec_system_visible("nes"));

	/* a single game inside a shown system */
	CHECK(sec_game_set("snes", "Zelda.sfc", 0) == SEC_OK);
	CHECK(!sec_game_rule("snes", "Zelda.sfc"));
	CHECK(!sec_game_visible("snes", "Zelda.sfc"));
	CHECK(sec_game_visible("snes", "Mario.sfc"));
	CHECK(sec_system_visible("snes"));	/* still one game left */

	/* a game name with a comma and a sub-folder slash survive */
	CHECK(sec_game_set("psx", "Final Fantasy, Disc 1/cue.cue", 0) ==
	      SEC_OK);
	CHECK(!sec_game_visible("psx", "Final Fantasy, Disc 1/cue.cue"));
	CHECK(sec_game_visible("psx", "Final Fantasy, Disc 2/cue.cue"));

	/* the lists are in the file and come back */
	CHECK(sec_init() == 0);
	CHECK(sec_child_on());
	CHECK(!sec_game_visible("snes", "Zelda.sfc"));
	CHECK(!sec_game_visible("psx", "Final Fantasy, Disc 1/cue.cue"));
	CHECK(!sec_app_visible("retroarch"));	/* blocked, and never anyway */
	CHECK(!sec_app_visible("pcsx4all"));	/* never available */
	CHECK(sec_list_count(SEC_LIST_APP) == 1);
	CHECK_STR(sec_list_item(SEC_LIST_APP, 0), "retroarch");
	CHECK(sec_list_count(SEC_LIST_GAME) == 2);
	CHECK_STR(sec_list_item(SEC_LIST_GAME, 0), "snes/Zelda.sfc");
	CHECK_STR(sec_list_item(SEC_LIST_GAME, 1),
		  "psx/Final Fantasy, Disc 1/cue.cue");
	CHECK(sec_list_item(SEC_LIST_GAME, 2) == NULL);
	CHECK(sec_list_count(SEC_LIST_SYS) == 0);

	/* leaving child mode brings all of it back; the lists stay for the
	 * next time child mode is on */
	CHECK(sec_child_set(0) == SEC_OK);
	CHECK(sec_settings_allowed());
	CHECK(sec_game_visible("snes", "Zelda.sfc"));
	CHECK(sec_child_set(1) == SEC_OK);
	CHECK(!sec_game_visible("snes", "Zelda.sfc"));
}

static void test_allow_mode(void)
{
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	CHECK(sec_mode_set(SEC_MODE_ALLOW) == SEC_OK);
	CHECK(sec_mode() == SEC_MODE_ALLOW);

	/* an empty allow list hides everything */
	CHECK(!sec_system_visible("nes"));
	CHECK(!sec_game_visible("nes", "Mario.nes"));
	CHECK(!sec_app_visible("retroarch"));
	CHECK(!sec_app_visible("pcsx4all"));

	/* apps are chosen on their own; the tab lives while one is visible.
	 * The two built-in emulators stay hidden whatever the allow list
	 * says (the owner's decision): the list is what the switch
	 * recorded, the refusal is the decision */
	CHECK(sec_app_set("retroarch", 1) == SEC_OK);
	CHECK(!sec_app_visible("retroarch"));	/* never in child mode */
	CHECK(!sec_app_visible("pcsx4all"));
	CHECK(sec_app_set("mupen64", 1) == SEC_OK);
	CHECK(sec_app_visible("mupen64"));	/* allowed: shows */
	CHECK(sec_list_count(SEC_LIST_APP) == 2);
	CHECK(sec_app_set("retroarch", 0) == SEC_OK);
	CHECK(sec_app_set("mupen64", 0) == SEC_OK);
	CHECK(sec_list_count(SEC_LIST_APP) == 0);

	/* an allowed system brings all its games, including ones added later */
	CHECK(sec_system_set("nes", 1) == SEC_OK);
	CHECK(sec_system_visible("nes"));
	CHECK(sec_game_visible("nes", "Mario.nes"));
	CHECK(sec_game_visible("nes", "Some Game Added Later.nes"));
	CHECK(!sec_system_visible("snes"));

	/* removing one game from an allowed system hides only that one */
	CHECK(sec_game_set("nes", "Mario.nes", 0) == SEC_OK);
	CHECK(!sec_game_visible("nes", "Mario.nes"));
	CHECK(sec_game_visible("nes", "Some Game Added Later.nes"));
	CHECK(sec_system_visible("nes"));
	CHECK(sec_list_count(SEC_LIST_GAME_HIDDEN) == 1);
	CHECK_STR(sec_list_item(SEC_LIST_GAME_HIDDEN, 0), "nes/Mario.nes");

	/* a single game from a system that is not allowed, and its system
	 * shows only because of it */
	CHECK(sec_game_set("snes", "Zelda.sfc", 1) == SEC_OK);
	CHECK(sec_system_visible("snes"));
	CHECK(sec_game_visible("snes", "Zelda.sfc"));
	CHECK(!sec_game_visible("snes", "Mario.sfc"));
	CHECK(sec_list_count(SEC_LIST_SYS) == 1);
	CHECK_STR(sec_list_item(SEC_LIST_SYS, 0), "nes");
	CHECK(sec_list_count(SEC_LIST_GAME) == 1);
	CHECK_STR(sec_list_item(SEC_LIST_GAME, 0), "snes/Zelda.sfc");

	/* a game whose system is not allowed at all: not even listed */
	CHECK(!sec_system_visible("gb"));

	/* taking the game away leaves the system hidden again */
	CHECK(sec_game_set("snes", "Zelda.sfc", 0) == SEC_OK);
	CHECK(!sec_system_visible("snes"));
	CHECK(sec_list_count(SEC_LIST_GAME) == 0);

	/* switching back to Block keeps Allow's lists untouched, and back */
	CHECK(sec_mode_set(SEC_MODE_BLOCK) == SEC_OK);
	CHECK(sec_system_visible("nes"));	/* nothing blocked */
	CHECK(sec_game_visible("snes", "Mario.sfc"));
	CHECK(sec_list_count(SEC_LIST_SYS) == 0);
	CHECK(sec_mode_set(SEC_MODE_ALLOW) == SEC_OK);
	CHECK(sec_system_visible("nes"));
	CHECK(!sec_game_visible("nes", "Mario.nes"));
	CHECK(sec_list_count(SEC_LIST_SYS) == 1);

	/* turning an allowed system off drops its single games too */
	CHECK(sec_game_set("nes", "Some Game Added Later.nes", 1) == SEC_OK);
	CHECK(sec_system_set("nes", 0) == SEC_OK);
	CHECK(!sec_system_visible("nes"));
	CHECK(sec_list_count(SEC_LIST_SYS) == 0);
	CHECK(sec_list_count(SEC_LIST_GAME) == 0);
	CHECK(sec_list_count(SEC_LIST_GAME_HIDDEN) == 0);

	/* all of it comes back after a restart */
	CHECK(sec_system_set("nes", 1) == SEC_OK);
	CHECK(sec_app_set("retroarch", 1) == SEC_OK);
	CHECK(sec_init() == 0);
	CHECK(sec_mode() == SEC_MODE_ALLOW);
	CHECK(sec_child_on());
	CHECK(sec_system_visible("nes"));
	CHECK(!sec_app_visible("retroarch"));	/* allowed, never anyway */
	CHECK(!sec_app_visible("pcsx4all"));
	CHECK(sec_list_count(SEC_LIST_SYS) == 1);
	CHECK(sec_list_count(SEC_LIST_APP) == 1);	/* the rule stands */
	/* and the Block list stayed empty through all of this */
	CHECK(sec_mode_set(SEC_MODE_BLOCK) == SEC_OK);
	CHECK(!sec_app_visible("retroarch"));	/* child still on */
	CHECK(!sec_app_visible("pcsx4all"));
	CHECK(sec_list_count(SEC_LIST_APP) == 0);
}

/* An entry for a folder covers what is in it (sub-folders of games): a
 * folder that was one game ("psx/Metal Gear Solid") and holds several now
 * (a category) is still blocked, or allowed, by the entry the parent made
 * for it, and a parent can block or allow a whole category. */
static void test_parent_entries(void)
{
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);

	/* block mode: the old key of the folder blocks its games, at any
	 * depth, and nothing that only starts like it */
	CHECK(sec_game_set("psx", "Metal Gear Solid", 0) == SEC_OK);
	CHECK(!sec_game_visible("psx", "Metal Gear Solid"));
	CHECK(!sec_game_visible("psx", "Metal Gear Solid/Disc 1.cue"));
	CHECK(!sec_game_visible("psx", "Metal Gear Solid/Disc 2.cue"));
	CHECK(!sec_game_visible("psx", "Metal Gear Solid/a/b/c.cue"));
	CHECK(!sec_game_rule("psx", "Metal Gear Solid/Disc 1.cue"));
	CHECK(sec_game_visible("psx", "Metal Gear Solid 2/Disc 1.cue"));
	CHECK(sec_game_visible("psx", "Metal Gear/Disc 1.cue"));
	CHECK(sec_game_visible("psx", "Metal Gear Solid.cue"));
	CHECK(sec_game_visible("snes", "Metal Gear Solid/Disc 1.cue"));
	/* a category blocked whole */
	CHECK(sec_game_set("psx", "Favorites/Sonic", 0) == SEC_OK);
	CHECK(!sec_game_visible("psx", "Favorites/Sonic/x.cue"));
	CHECK(!sec_game_visible("psx", "Favorites/Sonic/a/b.cue"));
	CHECK(sec_game_visible("psx", "Favorites/Mario/x.cue"));
	CHECK(sec_game_visible("psx", "Favorites/Sonic2/x.cue"));
	/* the list is in the file and it comes back */
	CHECK(sec_init() == 0);
	CHECK(!sec_game_visible("psx", "Metal Gear Solid/Disc 2.cue"));
	CHECK(!sec_game_visible("psx", "Favorites/Sonic/x.cue"));
	/* a game unblocked: its own entry goes, the parent's stays */
	CHECK(sec_game_set("psx", "Metal Gear Solid/Disc 1.cue", 1) == SEC_OK);
	CHECK(!sec_game_visible("psx", "Metal Gear Solid/Disc 1.cue"));
	CHECK(sec_game_set("psx", "Metal Gear Solid", 1) == SEC_OK);
	CHECK(sec_game_visible("psx", "Metal Gear Solid/Disc 1.cue"));

	/* allow mode: the entry of the folder allows what is in it, a hidden
	 * entry at any depth beats it, and what nothing names stays hidden */
	CHECK(sec_mode_set(SEC_MODE_ALLOW) == SEC_OK);
	CHECK(!sec_game_visible("psx", "Metal Gear Solid/Disc 1.cue"));
	CHECK(sec_game_set("psx", "Metal Gear Solid", 1) == SEC_OK);
	CHECK(sec_system_visible("psx"));
	CHECK(sec_game_visible("psx", "Metal Gear Solid/Disc 1.cue"));
	CHECK(sec_game_visible("psx", "Metal Gear Solid/a/b/c.cue"));
	CHECK(sec_game_rule("psx", "Metal Gear Solid/Disc 1.cue"));
	CHECK(!sec_game_visible("psx", "Metal Gear Solid 2/Disc 1.cue"));
	CHECK(!sec_game_visible("psx", "Other/x.cue"));
	CHECK(!sec_game_visible("snes", "Metal Gear Solid/Disc 1.cue"));
	/* one game of the allowed folder hidden: it is the only one gone */
	CHECK(sec_game_set("psx", "Metal Gear Solid/Disc 2.cue", 0) == SEC_OK);
	CHECK(!sec_game_visible("psx", "Metal Gear Solid/Disc 2.cue"));
	CHECK(!sec_game_rule("psx", "Metal Gear Solid/Disc 2.cue"));
	CHECK(sec_game_visible("psx", "Metal Gear Solid/Disc 1.cue"));
	CHECK(sec_list_count(SEC_LIST_GAME_HIDDEN) == 1);
	/* a folder hidden inside it hides what is below it */
	CHECK(sec_game_set("psx", "Metal Gear Solid/Extras", 0) == SEC_OK);
	CHECK(!sec_game_visible("psx", "Metal Gear Solid/Extras/x.cue"));
	CHECK(!sec_game_visible("psx", "Metal Gear Solid/Extras/y/z.cue"));
	CHECK(sec_game_visible("psx", "Metal Gear Solid/Extras2/x.cue"));
	/* hiding wins over allowing at every depth: the folder allowed and
	 * hidden by two entries is hidden */
	CHECK(sec_game_set("psx", "Metal Gear Solid/Extras", 1) == SEC_OK);
	CHECK(sec_game_visible("psx", "Metal Gear Solid/Extras/x.cue"));
	/* all of it comes back after a restart */
	CHECK(sec_init() == 0);
	CHECK(sec_game_visible("psx", "Metal Gear Solid/Disc 1.cue"));
	CHECK(!sec_game_visible("psx", "Metal Gear Solid/Disc 2.cue"));
	CHECK(!sec_game_visible("psx", "Other/x.cue"));
	/* an entry that does not fit is hidden, not allowed by default */
	{
		char big[600];

		memset(big, 'x', sizeof(big) - 1);
		big[sizeof(big) - 1] = 0;
		CHECK(!sec_game_visible("psx", big));
		memcpy(big, "Metal Gear Solid/", 17);
		CHECK(!sec_game_visible("psx", big));
	}
}

static void test_list_remove(void)
{
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);

	/* a blocked game, removed through the entry itself: the setter of
	 * the same state is a no-op for an entry already on the list, so
	 * the page's stale rows need this */
	CHECK(sec_game_set("nes", "Mario.nes", 0) == SEC_OK);
	CHECK(!sec_game_visible("nes", "Mario.nes"));
	CHECK(sec_list_remove(SEC_LIST_GAME, "nes/Mario.nes") == 0);
	CHECK(sec_list_count(SEC_LIST_GAME) == 0);
	CHECK(sec_game_visible("nes", "Mario.nes"));
	/* not on the list: nothing removed */
	CHECK(sec_list_remove(SEC_LIST_GAME, "nes/Gone.nes") == -1);
	CHECK(sec_list_remove(SEC_LIST_GAME, NULL) == -1);

	/* systems and apps, the same shape */
	CHECK(sec_system_set("snes", 0) == SEC_OK);
	CHECK(!sec_system_visible("snes"));
	CHECK(sec_list_remove(SEC_LIST_SYS, "snes") == 0);
	CHECK(sec_system_visible("snes"));
	CHECK(sec_app_set("mupen64", 0) == SEC_OK);
	CHECK(sec_list_remove(SEC_LIST_APP, "mupen64") == 0);
	CHECK(sec_app_visible("mupen64"));

	/* allow mode: the hidden-game exceptions go too */
	CHECK(sec_mode_set(SEC_MODE_ALLOW) == SEC_OK);
	CHECK(sec_system_set("snes", 1) == SEC_OK);
	CHECK(sec_game_set("snes", "Zelda.sfc", 0) == SEC_OK);
	CHECK(sec_list_count(SEC_LIST_GAME_HIDDEN) == 1);
	CHECK(sec_list_remove(SEC_LIST_GAME_HIDDEN, "snes/Zelda.sfc") == 0);
	CHECK(sec_list_count(SEC_LIST_GAME_HIDDEN) == 0);
	CHECK(sec_game_visible("snes", "Zelda.sfc"));
	/* block mode has no hidden-game list to remove from */
	CHECK(sec_mode_set(SEC_MODE_BLOCK) == SEC_OK);
	CHECK(sec_list_remove(SEC_LIST_GAME_HIDDEN, "snes/Zelda.sfc") == -1);
	CHECK(sec_list_remove(99, "snes") == -1);

	/* the removals are written back */
	CHECK(sec_init() == 0);
	CHECK(sec_child_on());
	CHECK(sec_list_count(SEC_LIST_GAME) == 0);
	CHECK(sec_list_count(SEC_LIST_SYS) == 0);
	CHECK(sec_list_count(SEC_LIST_APP) == 0);
}

/* The child's favorites: one list for both rules, laid over their lists. A
 * marked game shows whatever those say, and its system with it; without the
 * mark it is what they say again; what is switched off loses its mark */
static void test_favorites(void)
{
	char big[400];
	int n, one;

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);

	/* the parent sets it with child mode off: it is told then too */
	CHECK(!sec_game_fav("snes", "Zelda.sfc"));
	CHECK(sec_game_fav_set("snes", "Zelda.sfc", 1) == SEC_OK);
	CHECK(sec_game_fav("snes", "Zelda.sfc"));
	CHECK(!sec_game_fav("snes", "Zelda"));
	CHECK(!sec_game_fav("snes", "Mario.sfc"));
	CHECK(!sec_game_fav("nes", "Zelda.sfc"));
	CHECK(!sec_game_fav("snes", NULL) && !sec_game_fav(NULL, "x"));
	/* a second time is no second entry */
	CHECK(sec_game_fav_set("snes", "Zelda.sfc", 1) == SEC_OK);
	CHECK(sec_list_count(SEC_LIST_FAV) == 1);
	CHECK_STR(sec_list_item(SEC_LIST_FAV, 0), "snes/Zelda.sfc");
	CHECK(sec_list_item(SEC_LIST_FAV, 1) == NULL);
	CHECK(sec_child_set(1) == SEC_OK);

	/* a blocked game: on with the mark, its block stays under it */
	CHECK(sec_game_set("snes", "Mario.sfc", 0) == SEC_OK);
	CHECK(sec_game_fav_set("snes", "Mario.sfc", 1) == SEC_OK);
	CHECK(sec_game_rule("snes", "Mario.sfc"));
	CHECK(sec_game_visible("snes", "Mario.sfc"));
	CHECK(sec_list_count(SEC_LIST_GAME) == 1);
	CHECK(sec_game_fav_set("snes", "Mario.sfc", 0) == SEC_OK);
	CHECK(!sec_game_rule("snes", "Mario.sfc"));
	CHECK(!sec_game_visible("snes", "Mario.sfc"));

	/* switched off, the mark goes; on again is not marked again */
	CHECK(sec_game_set("snes", "Zelda.sfc", 0) == SEC_OK);
	CHECK(!sec_game_fav("snes", "Zelda.sfc"));
	CHECK(!sec_game_visible("snes", "Zelda.sfc"));
	CHECK(sec_game_set("snes", "Zelda.sfc", 1) == SEC_OK);
	CHECK(!sec_game_fav("snes", "Zelda.sfc"));
	CHECK(sec_game_visible("snes", "Zelda.sfc"));

	/* a blocked system shows with its favorite, and with nothing else */
	CHECK(sec_system_set("psx", 0) == SEC_OK);
	CHECK(sec_game_fav_set("psx", "Tekken/disc.cue", 1) == SEC_OK);
	CHECK(!sec_system_rule("psx"));
	CHECK(sec_system_visible("psx"));
	CHECK(sec_system_set("ps", 0) == SEC_OK);
	CHECK(!sec_system_visible("ps"));	/* another one's name */
	CHECK(sec_game_fav("psx", "Tekken/disc.cue"));
	CHECK(sec_system_set("ps", 1) == SEC_OK);
	CHECK(sec_game_visible("psx", "Tekken/disc.cue"));
	CHECK(!sec_game_visible("psx", "Tekken/other.cue"));
	CHECK(!sec_game_visible("psx", "Other.cue"));
	/* a mark on a folder is no mark on the games in it */
	CHECK(sec_game_fav_set("psx", "Tekken/disc.cue", 0) == SEC_OK);
	CHECK(sec_game_fav_set("psx", "Tekken", 1) == SEC_OK);
	CHECK(!sec_game_fav("psx", "Tekken/disc.cue"));
	CHECK(!sec_game_visible("psx", "Tekken/disc.cue"));
	CHECK(sec_game_fav_set("psx", "Tekken", 0) == SEC_OK);
	CHECK(!sec_system_visible("psx"));
	/* a blocked folder, one game of it marked */
	CHECK(sec_game_set("nes", "Cat", 0) == SEC_OK);
	CHECK(sec_game_fav_set("nes", "Cat/a.nes", 1) == SEC_OK);
	CHECK(sec_game_visible("nes", "Cat/a.nes"));
	CHECK(sec_game_rule("nes", "Cat/a.nes"));
	CHECK(!sec_game_visible("nes", "Cat/b.nes"));

	/* a system switched off takes the marks in it along, no others */
	CHECK(sec_game_fav_set("nesx", "c.nes", 1) == SEC_OK);
	CHECK(sec_system_set("nes", 1) == SEC_OK);
	CHECK(sec_game_fav("nes", "Cat/a.nes"));
	CHECK(sec_system_set("nes", 0) == SEC_OK);
	CHECK(!sec_game_fav("nes", "Cat/a.nes"));
	CHECK(!sec_system_visible("nes"));
	CHECK(sec_game_fav("nesx", "c.nes"));

	/* Allow selected has the same marks. Nothing is allowed yet: one game
	 * shows, and allowing nothing else is not its doing */
	CHECK(sec_mode_set(SEC_MODE_ALLOW) == SEC_OK);
	CHECK(sec_list_count(SEC_LIST_FAV) == 1);
	CHECK(sec_game_visible("nesx", "c.nes"));
	CHECK(sec_game_rule("nesx", "c.nes"));
	CHECK(sec_system_visible("nesx"));
	CHECK(!sec_system_rule("nesx"));
	CHECK(!sec_game_visible("nesx", "d.nes"));
	CHECK(sec_list_count(SEC_LIST_GAME) == 0);
	CHECK(sec_game_fav_set("nesx", "c.nes", 0) == SEC_OK);
	CHECK(!sec_game_visible("nesx", "c.nes"));
	CHECK(!sec_system_visible("nesx"));
	/* an allowed system's hidden game */
	CHECK(sec_system_set("gb", 1) == SEC_OK);
	CHECK(sec_game_set("gb", "a.gb", 0) == SEC_OK);
	CHECK(sec_game_fav_set("gb", "a.gb", 1) == SEC_OK);
	CHECK(sec_game_visible("gb", "a.gb"));
	CHECK(sec_list_count(SEC_LIST_GAME_HIDDEN) == 1);
	CHECK(sec_game_set("gb", "a.gb", 0) == SEC_OK);
	CHECK(!sec_game_fav("gb", "a.gb"));
	CHECK(!sec_game_visible("gb", "a.gb"));
	CHECK(sec_game_fav_set("gb", "b.gb", 1) == SEC_OK);
	CHECK(sec_system_set("gb", 0) == SEC_OK);
	CHECK(!sec_game_fav("gb", "b.gb"));
	CHECK(!sec_system_visible("gb"));
	/* Block selected's lists were never touched from here */
	CHECK(sec_mode_set(SEC_MODE_BLOCK) == SEC_OK);
	CHECK(!sec_game_visible("snes", "Mario.sfc"));
	CHECK(sec_list_count(SEC_LIST_SYS) == 2);	/* psx, nes */
	CHECK(sec_list_count(SEC_LIST_GAME) == 2);	/* Mario, nes/Cat */

	/* on the card, and there after a restart, whatever the name holds */
	CHECK(sec_list_count(SEC_LIST_FAV) == 0);
	CHECK(strstr(slurp(SEC_FILE), "fav_game=") == NULL);
	CHECK(sec_game_fav_set("snes", "A = B, 1/x y.sfc", 1) == SEC_OK);
	CHECK(sec_game_fav_set("psx", "Tekken/disc.cue", 1) == SEC_OK);
	CHECK(strstr(slurp(SEC_FILE),
		     "\nfav_game=snes/A = B, 1/x y.sfc\n") != NULL);
	CHECK(sec_init() == 0);
	CHECK(sec_list_count(SEC_LIST_FAV) == 2);
	CHECK(sec_game_fav("snes", "A = B, 1/x y.sfc"));
	CHECK(sec_game_visible("psx", "Tekken/disc.cue"));
	CHECK(!sec_game_visible("psx", "Other.cue"));

	/* one entry by its key (a stale row) */
	CHECK(sec_list_remove(SEC_LIST_FAV, "psx/Tekken/disc.cue") == 0);
	CHECK(sec_list_remove(SEC_LIST_FAV, "psx/Tekken/disc.cue") == -1);
	CHECK(!sec_system_visible("psx"));

	/* a folder's entry taken apart: the game gets an entry of its own,
	 * and a favorite stays one, in one save */
	n = opens;
	CHECK(sec_game_fav_set("gb", "k.gb", 1) == SEC_OK);
	one = opens - n;		/* the opens of one save */
	CHECK(one > 0);
	n = opens;
	CHECK(sec_game_list_off("gb", "k.gb") == SEC_OK);
	CHECK(opens - n == one);
	CHECK(sec_game_fav("gb", "k.gb"));
	CHECK(sec_game_visible("gb", "k.gb"));
	CHECK(sec_game_list_off("gb", "l.gb") == SEC_OK);
	CHECK(!sec_game_fav("gb", "l.gb"));
	CHECK(!sec_game_visible("gb", "l.gb"));
	CHECK(sec_game_list_off("gb", NULL) == -1);
	CHECK(sec_game_list_off(NULL, "l.gb") == -1);
	/* the row of both (a stale one): they go together, in one save */
	n = opens;
	CHECK(sec_list_remove(SEC_LIST_GAME, "gb/k.gb") == 0);
	CHECK(opens - n == one);
	CHECK(!sec_game_fav("gb", "k.gb"));
	CHECK(strstr(slurp(SEC_FILE), "gb/k.gb") == NULL);
	CHECK(sec_mode_set(SEC_MODE_ALLOW) == SEC_OK);
	CHECK(sec_system_set("gb", 1) == SEC_OK);
	CHECK(sec_game_list_off("gb", "k.gb") == SEC_OK);
	CHECK(sec_game_fav_set("gb", "k.gb", 1) == SEC_OK);
	CHECK(sec_list_remove(SEC_LIST_GAME_HIDDEN, "gb/k.gb") == 0);
	CHECK(!sec_game_fav("gb", "k.gb"));
	/* (named by the list's own text, which goes with its entry) */
	CHECK(sec_game_set("nes", "m.nes", 1) == SEC_OK);
	CHECK(sec_game_fav_set("nes", "m.nes", 1) == SEC_OK);
	CHECK(sec_list_remove(SEC_LIST_GAME,
			      sec_list_item(SEC_LIST_GAME, 0)) == 0);
	CHECK(sec_list_count(SEC_LIST_GAME) == 0);
	CHECK(!sec_game_fav("nes", "m.nes"));
	CHECK(sec_mode_set(SEC_MODE_BLOCK) == SEC_OK);

	/* what is no key of a game is not marked */
	memset(big, 'a', sizeof(big) - 1);
	big[sizeof(big) - 1] = 0;
	CHECK(sec_game_fav_set("snes", big, 1) == -1);
	CHECK(!sec_game_fav("snes", big));
	CHECK(sec_game_fav_set("snes", NULL, 1) == -1);
	CHECK(sec_game_fav_set(NULL, "x", 1) == -1);
	CHECK(sec_list_count(SEC_LIST_FAV) == 1);
}

static void test_child_needs_pin(void)
{
	fresh();
	CHECK(sec_child_set(1) == -1);
	CHECK(!sec_child_on());
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	/* changing the PIN is not a fresh setup: child mode stays on
	 * (the owner's decision - the old code switched it off in
	 * silence) */
	CHECK(sec_set_pin("5678") == SEC_OK);
	CHECK(sec_child_on());
	/* removing the PIN is the other thing: leaving child mode asks
	 * for the PIN, which is about to be gone, so it goes with it */
	CHECK(sec_remove_pin() == SEC_OK);
	CHECK(!sec_child_on());
}

/* the saves' profile follows child mode, never the mode's lists */
static void test_save_profile(void)
{
	fresh();
	CHECK_STR(sec_save_profile(), "");
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK_STR(sec_save_profile(), "");
	CHECK(sec_child_set(1) == SEC_OK);
	CHECK_STR(sec_save_profile(), "child");
	CHECK(sec_init() == 0);
	CHECK(sec_child_on());
	CHECK_STR(sec_save_profile(), "child");
	CHECK(sec_child_set(0) == SEC_OK);
	CHECK_STR(sec_save_profile(), "");
	CHECK(sec_init() == 0);
	CHECK_STR(sec_save_profile(), "");
	CHECK(sec_remove_pin() == SEC_OK);
	CHECK_STR(sec_save_profile(), "");
}

/* ------------------------------------------------------- play limit */

/* tick through seconds, in one-second steps, as the game loop does - a
 * press every second, as a played game has: the idle pause (the count
 * stops SEC_IDLE_MS after the last press) must not bite */
static long long play_for(long long from, int seconds, int *events)
{
	long long t = from;
	int e = 0, i;

	for (i = 0; i < seconds; i++) {
		t += 1000;
		sec_press(t);
		e |= sec_play_tick(t);
	}
	if (events)
		*events = e;
	return t;
}

static void test_play_limit(void)
{
	long long t;
	int e;
	char banner[64];

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	/* the allowance only counts in child mode */
	CHECK(sec_limit_set(12) == SEC_OK);
	CHECK(sec_play_left_s() == -1);
	CHECK(sec_child_set(1) == SEC_OK);
	CHECK(sec_play_left_s() == 12 * 60);

	sec_play_start(0);
	CHECK(sec_play_used_s() == 0);
	t = play_for(0, 119, &e);
	CHECK(e == 0);
	CHECK(sec_play_used_s() == 119);
	banner[0] = 0;
	CHECK(sec_play_banner(banner, sizeof(banner), e) == 0);
	CHECK(banner[0] == 0);
	t = play_for(t, 1, &e);		/* 2 minutes used: 10 min left */
	CHECK(e == SEC_WARN_10);
	CHECK(sec_play_banner(banner, sizeof(banner), e) == 1);
	CHECK_STR(banner, "X7_OSD timer 10\n");
	t = play_for(t, 479, &e);	/* 599 s used: 121 s left */
	CHECK(e == 0);
	t = play_for(t, 1, &e);		/* 600 s used: 120 s left */
	CHECK(e == SEC_WARN_2);
	CHECK(sec_play_banner(banner, sizeof(banner), e) == 1);
	CHECK_STR(banner, "X7_OSD timer 2\n");
	t = play_for(t, 119, &e);	/* 719 s used: 1 s left */
	CHECK(e == 0);
	t = play_for(t, 1, &e);		/* the allowance is used up */
	CHECK(e == SEC_OVER);
	CHECK(sec_play_banner(banner, sizeof(banner), e) == 1);
	CHECK_STR(banner, "X7_OSD timer 0\n");
	CHECK(sec_play_left_s() == 0);
	CHECK(sec_play_used_s() == 720);
	/* the lock is up, and stays up: no waiting lifts it */
	CHECK(sec_limit_locked());
	/* it is said once */
	CHECK(sec_play_tick(t + 1000) == 0);
	sec_play_stop(t + 1000);

	/* the round is on the card and survives a restart: still locked */
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=721") != NULL);
	CHECK(sec_init() == 0);
	CHECK(sec_play_used_s() == 721);
	CHECK(sec_play_left_s() == 0);
	CHECK(sec_limit_locked());

	/* the PIN alone does not lift the lock: it is not a new round */
	CHECK(sec_verify_pin("1234") == SEC_OK);
	CHECK(sec_limit_locked());

	/* "New day" after the PIN: the count at zero, a fresh round */
	CHECK(sec_new_day() == SEC_OK);
	CHECK(!sec_limit_locked());
	CHECK(sec_play_used_s() == 0);
	CHECK(sec_play_left_s() == 12 * 60);
	CHECK(sec_init() == 0);
	CHECK(sec_play_used_s() == 0);
	CHECK(!sec_limit_locked());
}

/* counting stops when the game ends, and the count is written when the
 * game starts and at least every 30 s, so a hard power-off gains at most
 * 30 s of play (child mode starts without a PIN: a power cycle is free) */
static void test_play_flush(void)
{
	long long t;

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_limit_set(60) == SEC_OK);
	/* the reset is on the card with the new terms: sec_limit_set
	 * writes the usage file too (a crash before the next flush would
	 * otherwise bring the last round's time back) */
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=0\n") != NULL);
	CHECK(sec_child_set(1) == SEC_OK);

	sec_play_start(0);
	/* the start writes the count as it stands */
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=0\n") != NULL);
	t = play_for(0, 29, NULL);
	/* the file is still the start's: the 30 s mark has not come */
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=0\n") != NULL);
	t = play_for(t, 1, NULL);
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=30\n") != NULL);
	t = play_for(t, 29, NULL);
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=30\n") != NULL);
	t = play_for(t, 1, NULL);
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=60\n") != NULL);
	/* a power cut now (no stop, no flush): the next start has 60 */
	CHECK(sec_init() == 0);
	CHECK(sec_play_used_s() == 60);

	/* a game that ends writes at once, and the time between games
	 * does not count */
	sec_play_start(t);
	t = play_for(t, 5, NULL);
	sec_play_stop(t + 100);
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=65\n") != NULL);
	CHECK(sec_play_tick(t + 600000) == 0);	/* not playing: nothing */
	CHECK(sec_play_used_s() == 65);
}

/* a used-up allowance survives a power cut: the start finds the lock up,
 * and no time passing lifts it - only the parent's "New day" does */
static void test_lock_survives_restart(void)
{
	long long t;
	int e;

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_limit_set(1) == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	sec_play_start(0);
	t = play_for(0, 60, &e);
	CHECK(e & SEC_OVER);
	sec_play_stop(t);
	CHECK(sec_limit_locked());
	/* the power is cut and comes back: the lock is still up, the count
	 * as it was (at most 30 s behind) */
	CHECK(sec_init() == 0);
	CHECK(sec_limit_locked());
	CHECK(sec_play_used_s() == 60);
	/* and a much later start - a usage file a day old - still locks:
	 * there is no rest that runs out, however long the console was off */
	write_text(SEC_USAGE_FILE, "played_s=999999\n");
	CHECK(sec_init() == 0);
	CHECK(sec_limit_locked());
	CHECK(sec_play_used_s() == 999999);
	/* only "New day" lifts it */
	CHECK(sec_new_day() == SEC_OK);
	CHECK(!sec_limit_locked());
	CHECK(sec_init() == 0);
	CHECK(!sec_limit_locked());
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=0") != NULL);
}

/* the in-game menu and standby hold the count: their time is no play, and
 * the warnings and the limit still come at the same played time after */
static void test_play_hold(void)
{
	long long t;
	int e, i;

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_limit_set(3) == SEC_OK);	/* 180 s */
	CHECK(sec_child_set(1) == SEC_OK);
	sec_play_start(0);
	t = play_for(0, 50, &e);		/* 130 s left: the 10 min one */
	CHECK(e == SEC_WARN_10);
	CHECK(sec_play_used_s() == 50);
	sec_play_hold(1, t);			/* the menu opens */
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=50\n") != NULL);
	for (i = 0; i < 100; i++) {		/* 100 s in the menu */
		t += 1000;
		CHECK(sec_play_tick(t) == 0);
	}
	CHECK(sec_play_used_s() == 50);
	sec_play_hold(1, t);			/* held twice: no change */
	sec_play_hold(0, t);			/* the game goes on */
	t = play_for(t, 9, &e);			/* played 59 */
	CHECK(e == 0);
	t += 1000;
	CHECK(sec_play_tick(t) == SEC_WARN_2);	/* at played 60, not before */
	/* standby, held the same way, right before the limit */
	t = play_for(t, 119, &e);		/* played 179 */
	CHECK(e == 0);
	sec_play_hold(1, t);
	for (i = 0; i < 600; i++) {
		t += 1000;
		CHECK(sec_play_tick(t) == 0);
	}
	CHECK(!sec_limit_locked());		/* standby did not use it up */
	sec_play_hold(0, t);
	t += 1000;
	CHECK(sec_play_tick(t) == SEC_OVER);	/* at played 180 */
	CHECK(sec_play_used_s() == 180);
	sec_play_stop(t);
}

/* the writes an hour of play costs: one at the start, one every 30 s,
 * one at the end (the warnings and the limit fall outside an allowance
 * this long) - about 120, never one a tick */
static void test_flush_count(void)
{
	char *was;
	long long t = 0;
	int i, writes = 0;

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_limit_set(180) == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	sec_play_start(0);
	was = strdup(slurp(SEC_USAGE_FILE));
	writes = 1;
	for (i = 0; i < 3600; i++) {
		t += 1000;
		sec_press(t);		/* a press every second, as play_for does */
		sec_play_tick(t);
		if (strcmp(slurp(SEC_USAGE_FILE), was)) {
			writes++;
			free(was);
			was = strdup(slurp(SEC_USAGE_FILE));
		}
	}
	sec_play_stop(t);
	if (strcmp(slurp(SEC_USAGE_FILE), was))
		writes++;
	free(was);
	printf("note: an hour of play wrote playtime %d times\n", writes);
	CHECK(writes >= 120 && writes <= 122);
}

/* an idle count does not rewrite the playtime file every 30 s: a flush is
 * only made when played_ms moved since the last write (L1) */
static void test_flush_only_on_change(void)
{
	long long t;
	int i;

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_limit_set(10) == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	sec_play_start(0);
	t = play_for(0, 5, NULL);	/* a last press at 5 s */
	/* no press now: the count runs to last_press + SEC_IDLE_MS and
	 * stops there; the ticks after it change nothing */
	t += SEC_IDLE_MS;
	sec_play_tick(t);
	/* the file goes: with the count standing still, nothing may bring
	 * it back (the old code wrote the same bytes every 30 s) */
	CHECK(unlink(SEC_USAGE_FILE) == 0);
	for (i = 0; i < 300; i++) {	/* 5 minutes at rest */
		t += 1000;
		CHECK(sec_play_tick(t) == 0);
	}
	CHECK(access(SEC_USAGE_FILE, F_OK) != 0);
	/* a press resumes the count: it moves, and the next flush writes */
	sec_press(t);
	t = play_for(t, 31, NULL);
	CHECK(access(SEC_USAGE_FILE, F_OK) == 0);
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=") != NULL);
	sec_play_stop(t);
}

/* an event (a warning, the limit going up) writes the card at once,
 * between events the 30 s cadence stands */
static void test_play_event_flush(void)
{
	char banner[64];
	int e;

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_limit_set(1) == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);

	sec_play_start(0);
	e = sec_play_tick(1000);
	CHECK(e == SEC_WARN_2);		/* a minute left: warn now */
	CHECK(sec_play_banner(banner, sizeof(banner), e) == 1);
	CHECK_STR(banner, "X7_OSD timer 1\n");	/* ...and not of two */
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=1\n") != NULL);

	play_for(1000, 29, &e);		/* ticks 2..30: nothing new */
	CHECK(e == 0);
	/* the file is still the one the warning wrote */
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=1\n") != NULL);
	play_for(30000, 28, &e);	/* ticks 31..58: the cadence's write */
	CHECK(e == 0);
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=31\n") != NULL);

	CHECK(sec_play_tick(59000) == 0);	/* one second left */
	CHECK(sec_play_tick(60000) == SEC_OVER);	/* the limit is up */
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=60\n") != NULL);
	sec_play_stop(61000);
}

/* a correct PIN after a clean run must not rewrite the card: only a
 * changed fail counter justifies a write */
static void test_verify_saves_only_on_change(void)
{
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	write_text(SEC_FILE, "marker=1\n");
	CHECK(sec_verify_pin("1234") == SEC_OK);
	/* nothing changed: the file is untouched */
	CHECK(strstr(slurp(SEC_FILE), "marker=1") != NULL);

	/* a failed try is a change: every one is on the card at once (a
	 * restart must not take it back), the marker gone with the rewrite */
	CHECK(sec_verify_pin("0000") == SEC_WRONG);
	CHECK(strstr(slurp(SEC_FILE), "marker=1") == NULL);
	CHECK(strstr(slurp(SEC_FILE), "fail=1\n") != NULL);

	/* the right PIN then resets the count, and that reset is the change
	 * worth writing */
	write_text(SEC_FILE, "marker=2\nfail=1\n");
	CHECK(sec_verify_pin("1234") == SEC_OK);
	CHECK(strstr(slurp(SEC_FILE), "marker=2") == NULL);
	CHECK(strstr(slurp(SEC_FILE), "fail=0") != NULL);
}

/* a stalled tick counts at most a minute, a clock that jumps does not
 * count at all */
static void test_play_tick_cap(void)
{
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_limit_set(60) == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	sec_play_start(0);
	CHECK(sec_play_tick(1000) == 0);
	CHECK(sec_play_used_s() == 1);
	CHECK(sec_play_tick(1000 + 900000) == 0);	/* a 15 minute stall */
	CHECK(sec_play_used_s() == 61);			/* one minute */
	CHECK(sec_play_tick(500) == 0);			/* backwards */
	CHECK(sec_play_used_s() == 61);
	sec_play_stop(502);
}

/* -------------------------------------------------- the idle pause */

/* no press for SEC_IDLE_MS (3 minutes): the count stops exactly at the
 * last press + 3 minutes - not when the stop is noticed - and a press
 * opens a new window from its moment */
static void test_idle_pause(void)
{
	long long t;
	int e, i;

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_limit_set(30) == SEC_OK);	/* no warn, no lock in range */
	CHECK(sec_child_set(1) == SEC_OK);
	sec_play_start(0);		/* the start is the baseline press */
	t = play_for(0, 100, &e);
	CHECK(e == 0);
	CHECK(sec_play_used_s() == 100);
	/* no press: the count runs on to 100 + 180 = 280 s of the clock
	 * and stops there, exactly - the ticks past it count nothing */
	for (i = 0; i < 300; i++) {
		t += 1000;
		CHECK(sec_play_tick(t) == 0);
	}
	CHECK(sec_play_used_s() == 280);
	/* a press between the ticks opens a new window, and the count
	 * goes on from the press's moment, not from the last tick: the
	 * half second before it is no play (the window closed 120 s ago,
	 * and the ticks past it counted nothing) - sec_press clamps the
	 * count's start to the press */
	t += 500;
	sec_press(t);
	t += 500;
	CHECK(sec_play_tick(t) == 0);
	CHECK(sec_play_used_s() == 280);	/* 280.5 s of play: the 281st
					   second is half in */
	/* the window runs from this press: 3 minutes more count */
	for (i = 0; i < 179; i++) {
		t += 1000;
		sec_press(t);
		CHECK(sec_play_tick(t) == 0);
	}
	CHECK(sec_play_used_s() == 459);	/* t = 580 s, last press 580 s */
	/* idle again: the count runs to 580 + 180 = 760 s of the clock and
	 * stops there - the window is from the LAST press, not from the
	 * pause */
	for (i = 0; i < 300; i++) {
		t += 1000;
		CHECK(sec_play_tick(t) == 0);
	}
	CHECK(sec_play_used_s() == 639);
	sec_play_stop(t);
}

/* the warnings and the limit come on PLAYED time: an idle pause pushes
 * them later on the clock, as the FN menu does */
static void test_idle_warning_limit(void)
{
	long long t;
	int e, i;

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_limit_set(12) == SEC_OK);	/* 720 s */
	CHECK(sec_child_set(1) == SEC_OK);
	sec_play_start(0);
	t = play_for(0, 120, &e);	/* played 120: the 10 min warn comes */
	CHECK(e == SEC_WARN_10);
	CHECK(sec_play_used_s() == 120);
	/* idle for 200 s (no press): the count runs on to 120 + 180 = 300 s
	 * of the clock and stops there - no further warn comes, it is on
	 * played time, not on the clock */
	for (i = 0; i < 200; i++) {
		t += 1000;
		CHECK(sec_play_tick(t) == 0);
	}
	CHECK(sec_play_used_s() == 300);
	/* the press: the count goes on from the press's own moment (the
	 * idle second before it is no play), and the 2 min warn comes at
	 * played 600 - on the clock at 621 s, later than the 600 s it would
	 * have come at without the idle pause */
	t += 1000;
	sec_press(t);
	CHECK(sec_play_tick(t) == 0);
	CHECK(sec_play_used_s() == 300);
	t = play_for(t, 299, &e);	/* played 599: 121 s left, nothing */
	CHECK(e == 0);
	t += 1000;
	sec_press(t);
	CHECK(sec_play_tick(t) == SEC_WARN_2);
	CHECK(sec_play_used_s() == 600);
	/* the limit at played 720: on the clock, after the idle pause */
	t = play_for(t, 119, &e);	/* played 719: 1 s left, no event */
	CHECK(e == 0);
	t += 1000;
	sec_press(t);
	CHECK(sec_play_tick(t) == SEC_OVER);
	CHECK(sec_play_used_s() == 720);
	CHECK(sec_limit_locked());
	sec_play_stop(t);
}

/* "New day" from the lock screen: the count starts fresh, the lock lifts */
static void test_new_day(void)
{
	long long t;

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_limit_set(10) == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	sec_play_start(0);
	t = play_for(0, 600, NULL);	/* the 10 minute allowance */
	sec_play_stop(t);
	CHECK(sec_limit_locked());

	/* "New day" with the PIN: the count at zero, a fresh round */
	CHECK(sec_new_day() == SEC_OK);
	CHECK(!sec_limit_locked());
	CHECK(sec_play_used_s() == 0);
	CHECK(sec_play_left_s() == 10 * 60);
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=0") != NULL);

	/* and a restart sees the fresh round, not the old lock */
	CHECK(sec_init() == 0);
	CHECK(!sec_limit_locked());
	CHECK(sec_play_left_s() == 10 * 60);
}

/* a usage file that is there with no count in it: what was played is not
 * known, so the allowance does not come back - until the parent's "New day"
 * or a new allowance writes a good file */
static void test_usage_damaged(void)
{
	static const char *const bad[] = {
		"", "played_s=nonsense\nrest_s=30\n", "played_s=-5\n",
		"played_s=\n", "played_", "rest_s=30\n",
		"played_s=99999999999999999999\n",
	};
	size_t i;

	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		fresh();
		CHECK(sec_set_pin("1234") == SEC_OK);
		CHECK(sec_limit_set(10) == SEC_OK);
		CHECK(sec_child_set(1) == SEC_OK);
		write_text(SEC_USAGE_FILE, bad[i]);
		CHECK(sec_init() == -1);
		CHECK(sec_limit_locked());
		/* not for good: the parent's "New day" clears it */
		CHECK(sec_verify_pin("1234") == SEC_OK);
		CHECK(sec_new_day() == SEC_OK);
		CHECK(sec_init() == 0);
		CHECK(!sec_limit_locked());
		/* and so does a new allowance, with no PIN asked here */
		write_text(SEC_USAGE_FILE, bad[i]);
		CHECK(sec_init() == -1);
		CHECK(sec_limit_set(20) == SEC_OK);
		CHECK(sec_init() == 0);
		CHECK(!sec_limit_locked());
	}

	/* used up on the card: the allowance becomes it, and the lock is up
	 * after the restart - no rest runs out, none is kept */
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_limit_set(10) == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	write_text(SEC_USAGE_FILE, "played_s=700\n");
	CHECK(sec_init() == 0);
	CHECK(sec_limit_locked());
	CHECK(sec_play_used_s() == 700);
	/* the old rest keys (a card from before the rest was removed) are
	 * parsed and ignored: the lock is up, the count is what is there */
	write_text(SEC_USAGE_FILE,
		   "played_s=700\nrest_s=60\nrest_need_s=600\n");
	CHECK(sec_init() == 0);
	CHECK(sec_limit_locked());
	CHECK(sec_play_used_s() == 700);
}

/* /boot that did not mount (S00x7boot's marker): the missing files are
 * unreadable, never "no PIN" and "nothing played" (M1) */
static void test_boot_unmounted(void)
{
	fresh();
	CHECK(!sec_unreadable());
	write_text(SEC_BOOT_STATE, "mount-failed\n");
	CHECK(sec_init() == -1);
	CHECK(sec_unreadable());
	CHECK(sec_pin_set());		/* the boot lock stays up */
	CHECK(!sec_test_writable());
	/* the mount works again: a missing file is the normal "no PIN" */
	write_text(SEC_BOOT_STATE, "ok\n");
	CHECK(sec_init() == 0);
	CHECK(!sec_unreadable());
	CHECK(!sec_pin_set());
	CHECK(sec_test_writable());

	/* the playtime file the unmounted /boot hides fails closed too: a
	 * security file that reads fine, child mode and an allowance, and
	 * the count gone - the lock is up rather than the allowance back */
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_limit_set(10) == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	CHECK(unlink(SEC_USAGE_FILE) == 0);
	write_text(SEC_BOOT_STATE, "mount-failed\n");
	CHECK(sec_init() == -1);
	CHECK(sec_limit_locked());
	CHECK(sec_play_used_s() == 0);
	write_text(SEC_BOOT_STATE, "ok\n");
	CHECK(sec_init() == 0);
	CHECK(!sec_limit_locked());
}

/* a playtime file that is there but cannot be read whole fails closed: the
 * count is not known, so the allowance does not come back; the lines that
 * do parse are kept, never a guess of zero (L3) */
static void test_usage_unreadable(void)
{
	FILE *f;

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_limit_set(10) == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	/* a NUL in the file: not read whole, and 90 s are still there */
	write_text(SEC_USAGE_FILE, "played_s=90\n");
	f = fopen(SEC_USAGE_FILE, "ab");
	CHECK(f != NULL);
	if (f) {
		fputc(0, f);
		fclose(f);
	}
	CHECK(sec_init() == -1);
	CHECK(sec_play_used_s() == 90);
	CHECK(sec_limit_locked());	/* under the allowance, but unknown */
	/* the guess is not written over it; the security file is fine */
	sec_play_start(0);
	play_for(0, 40, NULL);
	sec_play_stop(40000);
	CHECK(strcmp(slurp(SEC_USAGE_FILE), "played_s=90\n") == 0);
	CHECK(sec_test_writable());
	/* a different check: a file that cannot be opened at all */
	unlink(SEC_USAGE_FILE);
	CHECK(mkdir(SEC_USAGE_FILE, 0700) == 0);
	CHECK(sec_init() == -1);
	CHECK(sec_limit_locked());
	CHECK(rmdir(SEC_USAGE_FILE) == 0);
	/* no file on a mounted /boot is the normal fresh round */
	CHECK(sec_init() == 0);
	CHECK(!sec_limit_locked());
	CHECK(sec_test_writable());
}

/* a file that cannot be read whole leaves the defaults in force and says
 * so; the card is never written over, so the parent's setup there stays */
static void test_readonly(void)
{
	fresh();
	/* the file is a directory: open() succeeds, read() fails */
	unlink(SEC_FILE);
	CHECK(mkdir(SEC_FILE, 0700) == 0);
	CHECK(sec_init() == -1);
	/* a read that failed is a file this run does not write over with
	 * what it can only guess at: the writes stay refused until the
	 * card can be read again */
	CHECK(!sec_test_writable());
	CHECK(sec_set_pin("1234") == SEC_IO);
	CHECK(sec_child_set(1) == -1);	/* no PIN could be loaded */
	CHECK(rmdir(SEC_FILE) == 0);
	CHECK(sec_init() == 0);
	CHECK(sec_test_writable());	/* the card reads again */
}

/* a PIN whose file has CRLF line ends (an editor on a PC) still works */
static void test_crlf(void)
{
	char hash[65], text[512];

	fresh();
	hex_of("4321", "ffeeddccbbaa99887766554433221100", 1000, hash);
	snprintf(text, sizeof(text),
		 "version=1\r\npin_len=4\r\npin_iters=1000\r\n"
		 "pin_salt=ffeeddccbbaa99887766554433221100\r\n"
		 "pin_hash=%s\r\nchild=1\r\nmode=block\r\n", hash);
	write_text(SEC_FILE, text);
	CHECK(sec_init() == 0);
	CHECK(sec_pin_set());
	CHECK(sec_child_on());
	CHECK(sec_verify_pin("4321") == SEC_OK);
}

/* 2500 blocked games with long names: more than the old 128 KiB read
 * bound, so the old code dropped the whole file (PIN and child mode
 * with it); the new bound reads it whole */
static void test_big_list(void)
{
	char hash[65], line[160];
	FILE *f;
	int i;

	fresh();
	hex_of("1973", "000102030405060708090a0b0c0d0e0f", 1000, hash);
	f = fopen(SEC_FILE, "we");
	CHECK(f != NULL);
	if (f) {
		fprintf(f, "version=1\npin_len=4\npin_iters=1000\n"
			"pin_salt=000102030405060708090a0b0c0d0e0f\n"
			"pin_hash=%s\nchild=1\nmode=block\n", hash);
		for (i = 0; i < 2500; i++) {
			snprintf(line, sizeof(line),
				 "block_game=nes/game%04d-"
				 "0123456789abcdefghijklmnopqrstuvwxyz"
				 "ABCDEFGHIJ\n", i);
			fputs(line, f);
		}
		fclose(f);
	}
	CHECK(sec_init() == 0);
	CHECK(sec_pin_set());
	CHECK(sec_child_on());
	CHECK(sec_list_count(SEC_LIST_GAME) == 2500);
	CHECK(sec_test_writable());
	CHECK(sec_game_rule("nes", "game0000-0123456789abcdefghijklmnopqrstuvwxyz"
			     "ABCDEFGHIJ") == 0);
	CHECK(sec_game_rule("snes", "game0000") == 1);
}

/* a NUL in the file (a power cut on FAT) must not drop the whole file:
 * the lines around it still load, and sec_init says the file is damaged */
static void test_nul_salvage(void)
{
	char hash[65], text[512];
	FILE *f;

	fresh();
	hex_of("1973", "000102030405060708090a0b0c0d0e0f", 1000, hash);
	snprintf(text, sizeof(text),
		 "version=1\npin_len=4\npin_iters=1000\n"
		 "pin_salt=000102030405060708090a0b0c0d0e0f\n"
		 "pin_hash=%s\nchild=1\n", hash);
	write_text(SEC_FILE, text);
	f = fopen(SEC_FILE, "ae");	/* a NUL tail, as a cut write leaves */
	CHECK(f != NULL);
	if (f) {
		fputc(0, f);
		fclose(f);
	}
	CHECK(sec_init() == -1);	/* damaged: the boot toast says so */
	CHECK(sec_pin_set());
	CHECK(sec_child_on());
	CHECK(!sec_test_writable());	/* the guess is not written over */
	CHECK(sec_verify_pin("1973") == SEC_OK);
	/* the PIN just entered proves the settings in memory: the next
	 * write repairs the file */
	CHECK(sec_test_writable());
	CHECK(sec_set_pin("43210") == SEC_OK);
	CHECK(strstr(slurp(SEC_FILE), "pin_len=5") != NULL);
}

/* the cool-down's level comes from the count on the card, not from
 * this boot's count: a restart does not restore the short cool-down */
static void test_cool_survives_restart(void)
{
	int i;

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	for (i = 0; i < 4; i++)
		CHECK(sec_verify_pin("0000") == SEC_WRONG);
	CHECK(sec_verify_pin("0000") == SEC_WAIT);	/* the 5th: trigger */
	CHECK(sec_wait_s() == 30);
	CHECK(strstr(slurp(SEC_FILE), "fail=5") != NULL);	/* on the card */

	/* a restart: the wall time and the card's count stay */
	CHECK(sec_init() == 0);
	CHECK(sec_wait_s() == 30);
	CHECK(sec_tries_left() == 0);	/* the wait is in force */

	/* the wait passes: one try is taken, and a wrong one starts the next
	 * cool-down at the next level, restart or not - the count is the
	 * card's (B2: it used to be this run's, five fresh tries each) */
	sec_clock_override(NOON + 31);
	CHECK(sec_wait_s() == 0);
	CHECK(sec_verify_pin("0000") == SEC_WAIT);
	CHECK(sec_wait_s() == 60);
	for (i = 0; i < 4; i++) {
		sec_clock_override(NOON + 31 + 61 * (i + 1) + 700 * i);
		CHECK(sec_init() == 0);
		CHECK(sec_verify_pin("0000") == SEC_WAIT);
	}
	/* 30 s doubled, capped at COOL_MAX */
	CHECK(sec_wait_s() == 600);
	CHECK(strstr(slurp(SEC_FILE), "fail=10") != NULL);
}

/* the wait never shows more than the longest cool-down: a wall time
 * far out (a clock set wrongly once, or a hand-edited file) is capped */
static void test_wait_cap(void)
{
	char text[1024];

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	snprintf(text, sizeof(text), "%sfail_until=%lld\n", slurp(SEC_FILE),
		 (long long)NOON + 86400LL * 400);
	write_text(SEC_FILE, text);
	CHECK(sec_init() == 0);
	CHECK(sec_wait_s() == 600);	/* capped, not 400 days */
	/* the cap does not unlock: the right PIN still waits */
	CHECK(sec_verify_pin("1234") == SEC_WAIT);
	/* but the wait itself was pulled in: it runs out like any other
	 * (it did not stay at 10:00 for 400 days) */
	sec_clock_override(NOON + 300);
	CHECK(sec_wait_s() == 300);
	sec_clock_override(NOON + 601);
	CHECK(sec_wait_s() == 0);
	CHECK(sec_verify_pin("1234") == SEC_OK);
	CHECK(strstr(slurp(SEC_FILE), "fail_until=0") != NULL);

	/* the same when the far end is reached in a run (no restart): a
	 * clock set back by a year after a cool-down started */
	CHECK(sec_set_pin("1234") == SEC_OK);
	sec_clock_override(NOON + 86400LL * 400);
	{
		int i;

		for (i = 0; i < 5; i++)
			sec_verify_pin("0000");
	}
	CHECK(sec_wait_s() == 30);
	sec_clock_override(NOON);	/* back by 400 days */
	CHECK(sec_wait_s() == 600);
	sec_clock_override(NOON + 601);
	CHECK(sec_verify_pin("1234") == SEC_OK);
}

/* every wrong try is on the card at once, not only the fifth: four
 * tries, a restart and one more are the fifth, and wait */
static void test_wrong_tries_saved(void)
{
	int i;

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	for (i = 0; i < 4; i++)
		CHECK(sec_verify_pin("0000") == SEC_WRONG);
	CHECK(strstr(slurp(SEC_FILE), "fail=4\n") != NULL);
	CHECK(sec_init() == 0);		/* a restart */
	CHECK(sec_tries_left() == 1);	/* the count is the card's */
	CHECK(sec_verify_pin("0000") == SEC_WAIT);
	CHECK(sec_wait_s() == 30);
	CHECK(strstr(slurp(SEC_FILE), "fail=5\n") != NULL);
}

/* child mode that could not be saved stays off: the console never runs
 * a mode the next start would not */
static void test_child_set_rollback(void)
{
	char tmp[600];

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	sec_tmp(tmp, sizeof(tmp));
	CHECK(mkdir(tmp, 0700) == 0);	/* the temp file cannot be made */
	CHECK(sec_child_set(1) == SEC_IO);
	CHECK(!sec_child_on());
	CHECK(rmdir(tmp) == 0);
	CHECK(sec_child_set(1) == SEC_OK);
	CHECK(sec_child_on());
	CHECK(mkdir(tmp, 0700) == 0);
	CHECK(sec_child_set(0) == SEC_IO);	/* off, not saved: stays on */
	CHECK(sec_child_on());
	CHECK(rmdir(tmp) == 0);
}

/* Every setter is transactional: a save that fails puts the live state
 * back as the card has it, so the console never runs a rule (or forgets a
 * PIN) the next start would not (the review's High 1) */
static void test_setter_rollback(void)
{
	long long t;

	fresh();
	/* a first PIN that cannot be saved does not appear */
	save_block();
	CHECK(sec_set_pin("1234") == SEC_IO);
	CHECK(!sec_pin_set());
	CHECK(!sec_boot_lock());
	save_unblock();
	CHECK(sec_set_pin("1234") == SEC_OK);

	CHECK(sec_system_set("psx", 0) == SEC_OK);	/* blocked */
	CHECK(sec_game_set("snes", "sonic.smc", 0) == SEC_OK);
	CHECK(sec_app_set("retroarch", 0) == SEC_OK);
	CHECK(sec_game_fav_set("snes", "zelda.smc", 1) == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	CHECK(sec_limit_set(10) == SEC_OK);
	CHECK(sec_boot_lock() == 1);

	save_block();
	/* the rule itself: still the one on the card */
	CHECK(sec_mode_set(SEC_MODE_ALLOW) == SEC_IO);
	CHECK(sec_mode() == SEC_MODE_BLOCK);
	/* the three list switches: nothing was added */
	CHECK(sec_system_set("nes", 0) == SEC_IO);
	CHECK(sec_system_rule("nes") == 1);
	CHECK(sec_game_set("nes", "mario.nes", 0) == SEC_IO);
	CHECK(sec_game_rule("nes", "mario.nes") == 1);
	CHECK(sec_app_set("demo", 0) == SEC_IO);
	CHECK(sec_app_rule("demo") == 1);
	/* a stored entry is not removed either */
	CHECK(sec_list_remove(SEC_LIST_SYS, "psx") == SEC_IO);
	CHECK(sec_list_count(SEC_LIST_SYS) == 1);
	CHECK(!sec_system_visible("psx"));
	CHECK(sec_list_remove(SEC_LIST_GAME, "snes/sonic.smc") == SEC_IO);
	CHECK(sec_list_count(SEC_LIST_GAME) == 1);
	CHECK(!sec_game_visible("snes", "sonic.smc"));
	CHECK(sec_list_remove(SEC_LIST_APP, "retroarch") == SEC_IO);
	CHECK(sec_list_count(SEC_LIST_APP) == 1);
	/* the child's favorites: no new one, and the one there stays, also
	 * when it was its switch or its system's that could not be saved */
	CHECK(sec_game_fav_set("nes", "mario.nes", 1) == SEC_IO);
	CHECK(!sec_game_fav("nes", "mario.nes"));
	CHECK(sec_game_fav_set("snes", "zelda.smc", 0) == SEC_IO);
	CHECK(sec_game_fav("snes", "zelda.smc"));
	CHECK(sec_game_set("snes", "zelda.smc", 0) == SEC_IO);
	CHECK(sec_game_fav("snes", "zelda.smc"));
	CHECK(sec_game_visible("snes", "zelda.smc"));
	CHECK(sec_system_set("snes", 0) == SEC_IO);
	CHECK(sec_game_fav("snes", "zelda.smc"));
	CHECK(sec_list_remove(SEC_LIST_FAV, "snes/zelda.smc") == SEC_IO);
	CHECK(sec_list_count(SEC_LIST_FAV) == 1);
	CHECK(sec_game_list_off("snes", "zelda.smc") == SEC_IO);
	CHECK(sec_list_count(SEC_LIST_GAME) == 1);
	/* one that is both: neither goes alone */
	save_unblock();
	CHECK(sec_game_list_off("snes", "zelda.smc") == SEC_OK);
	save_block();
	CHECK(sec_list_remove(SEC_LIST_GAME, "snes/zelda.smc") == SEC_IO);
	CHECK(sec_list_count(SEC_LIST_GAME) == 2);
	CHECK(sec_game_fav("snes", "zelda.smc"));
	/* the start-up lock stays on */
	CHECK(sec_boot_lock_set(0) == SEC_IO);
	CHECK(sec_boot_lock() == 1);

	/* the allowance: a failed change keeps both the terms and this
	 * round's count (and does not write a fresh round to the card) */
	sec_play_start(0);
	t = play_for(0, 300, NULL);		/* 5 of the 10 minutes */
	sec_play_stop(t);
	CHECK(sec_play_used_s() == 300);
	CHECK(sec_play_left_s() == 5 * 60);
	CHECK(sec_limit_set(60) == SEC_IO);
	CHECK(sec_limit_min() == 10);
	CHECK(sec_play_used_s() == 300);
	CHECK(sec_play_left_s() == 5 * 60);
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=300") != NULL);
	/* the same with the lock up: a failed "no limit" leaves it up */
	sec_play_start(t);
	t = play_for(t, 300, NULL);		/* the allowance used up */
	sec_play_stop(t);
	CHECK(sec_limit_locked());
	CHECK(sec_limit_set(0) == SEC_IO);
	CHECK(sec_limit_min() == 10);
	CHECK(sec_limit_locked());
	CHECK(sec_play_used_s() == 600);
	save_unblock();

	/* nothing refused is on the card or live afterwards */
	CHECK(sec_mode() == SEC_MODE_BLOCK);
	CHECK(sec_limit_min() == 10);
	CHECK(sec_child_on());
	CHECK(sec_pin_set());
}

/* A PIN removal that could not be saved leaves the PIN and child mode
 * live: the session must keep hiding what the child may not start, and
 * the card keeps both (the review's High 1, the strongest case) */
static void test_remove_pin_rollback(void)
{
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_system_set("psx", 0) == SEC_OK);
	CHECK(sec_game_set("snes", "sonic.smc", 0) == SEC_OK);
	CHECK(sec_app_set("demo", 0) == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	CHECK(sec_boot_lock() == 1);

	save_block();
	CHECK(sec_remove_pin() == SEC_IO);
	/* the session still has the PIN, child mode, the rules and the
	 * lock */
	CHECK(sec_pin_set());
	CHECK(sec_child_on());
	CHECK(sec_boot_lock());
	CHECK(sec_verify_pin("1234") == SEC_OK);
	/* the launch checks the pages and x7-launch read */
	CHECK(!sec_system_visible("psx"));
	CHECK(!sec_game_visible("snes", "sonic.smc"));
	CHECK(sec_game_visible("snes", "mario.smc"));
	CHECK(!sec_app_visible("demo"));
	CHECK(!sec_settings_allowed());
	CHECK(sec_save_profile()[0] != 0);	/* still "child" */
	save_unblock();

	/* the card was not touched: both are still in it, and a restart
	 * agrees */
	CHECK(strstr(slurp(SEC_FILE), "pin_hash=") != NULL);
	CHECK(strstr(slurp(SEC_FILE), "child=1") != NULL);
	CHECK(sec_init() == 0);
	CHECK(sec_pin_set());
	CHECK(sec_child_on());
	CHECK(sec_verify_pin("1234") == SEC_OK);
	CHECK(!sec_game_visible("snes", "sonic.smc"));

	/* the removal goes through when the card takes it */
	CHECK(sec_remove_pin() == SEC_OK);
	CHECK(!sec_pin_set());
	CHECK(!sec_child_on());
	CHECK(!sec_boot_lock());
	CHECK(sec_init() == 0);
	CHECK(!sec_pin_set());
	CHECK(!sec_child_on());
}

/* a file that could not be read at all is not "no file": the lock stays
 * up, no PIN is invented, and nothing is written until the card can be
 * read again */
static void test_unreadable(void)
{
	if (geteuid() == 0) {
		/* root walks through the permission bits: nothing to test */
		printf("note: unreadable test skipped (running as root)\n");
		return;
	}
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(!sec_unreadable());
	CHECK(chmod(SEC_FILE, 000) == 0);
	CHECK(sec_init() == -1);
	CHECK(sec_unreadable());	/* the boot lock says so */
	CHECK(sec_pin_set());		/* the lock stays up */
	CHECK(!sec_test_writable());
	/* every input is wrong; nothing is counted against a file that
	 * could not be written anyway */
	CHECK(sec_verify_pin("1234") == SEC_WRONG);
	CHECK(sec_verify_pin("0000") == SEC_WRONG);
	CHECK(sec_wait_s() == 0);	/* no try was counted */
	CHECK(sec_set_pin("5678") == SEC_IO);
	CHECK(sec_child_set(1) == -1);	/* no PIN could be loaded */
	/* the card reads again: the settings come back as they were */
	CHECK(chmod(SEC_FILE, 0600) == 0);
	CHECK(sec_init() == 0);
	CHECK(!sec_unreadable());
	CHECK(sec_pin_set());
	CHECK(sec_verify_pin("1234") == SEC_OK);
	CHECK(sec_set_pin("5678") == SEC_OK);
}

/* a crash between the temp file's write and the rename leaves it
 * behind. With the file missing, a whole temp file takes its place
 * (renamed, so it lasts past this boot); beside a file that reads fine it
 * is a leftover and goes at boot, so deleting "security" on a PC can
 * never bring an old PIN back from it; and a leftover temp file must not
 * fail every save from then on */
static void test_tmp_fallback(void)
{
	char hash[65], text[512], tmp[600];

	sec_tmp(tmp, sizeof(tmp));
	fresh();
	hex_of("4321", "ffeeddccbbaa99887766554433221100", 1000, hash);
	snprintf(text, sizeof(text),
		 "version=1\npin_len=4\npin_iters=1000\n"
		 "pin_salt=ffeeddccbbaa99887766554433221100\n"
		 "pin_hash=%s\nchild=1\nmode=block\n", hash);
	/* the real file is gone (a crash took it between the write and
	 * the rename); the temp file holds the last saved state */
	write_text(tmp, text);
	CHECK(sec_init() == 0);
	CHECK(sec_pin_set());
	CHECK(sec_child_on());
	CHECK(access(tmp, F_OK) != 0);	/* renamed into the file's place */
	CHECK(strcmp(slurp(SEC_FILE), text) == 0);
	CHECK(sec_init() == 0);		/* the next boot: still there */
	CHECK(sec_pin_set());
	CHECK(sec_verify_pin("4321") == SEC_OK);

	/* a stale temp file beside a file that reads fine (the crash left
	 * both): the boot deletes it... */
	write_text(tmp, text);
	CHECK(sec_init() == 0);
	CHECK(access(tmp, F_OK) != 0);
	/* ...so the parent who deletes "security" on a PC gets no PIN back */
	CHECK(unlink(SEC_FILE) == 0);
	CHECK(sec_init() == 0);
	CHECK(!sec_pin_set());
	CHECK(!sec_child_on());

	/* a damaged temp file with the file missing: what parses loads
	 * (the lock does not fail open), the writes stay refused, and it
	 * is not renamed over or dropped - the recovery deletes it */
	fresh();
	write_text(tmp, text);
	{
		FILE *f = fopen(tmp, "ab");

		CHECK(f != NULL);
		if (f) {
			fputc(0, f);	/* a NUL: damaged */
			fclose(f);
		}
	}
	CHECK(sec_init() == -1);
	CHECK(sec_pin_set());
	CHECK(!sec_test_writable());
	CHECK(access(tmp, F_OK) == 0);
	CHECK(access(SEC_FILE, F_OK) != 0);
	CHECK(unlink(tmp) == 0);

	/* a leftover temp file must not fail every save from then on:
	 * the next write drops it and goes through */
	fresh();
	CHECK(sec_set_pin("4321") == SEC_OK);
	write_text(tmp, "junk\n");
	CHECK(sec_set_pin("5678") == SEC_OK);
	CHECK(access(tmp, F_OK) != 0);	/* renamed over the file */
	CHECK(strstr(slurp(SEC_FILE), "pin_len=4") != NULL);
	CHECK(sec_verify_pin("5678") == SEC_OK);
}

/* the built-in emulators and the File Manager are never available in child
 * mode, whatever the lists say (the owner's decision) */
static void test_never_child_apps(void)
{
	/* the pure id check: no lists, no child mode involved */
	CHECK(sec_app_never_child("retroarch"));
	CHECK(sec_app_never_child("pcsx4all"));
	CHECK(sec_app_never_child("files"));
	CHECK(!sec_app_never_child("Files"));
	CHECK(!sec_app_never_child("mupen64"));
	CHECK(!sec_app_never_child("RetroArch"));	/* exact ids only */
	CHECK(!sec_app_never_child(""));
	CHECK(!sec_app_never_child(NULL));

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	/* child mode off: all of it is available */
	CHECK(sec_app_visible("retroarch"));
	CHECK(sec_app_visible("pcsx4all"));
	CHECK(sec_app_visible("files"));
	CHECK(sec_app_visible("mupen64"));

	CHECK(sec_child_set(1) == SEC_OK);
	/* child mode on: these are hidden whatever the lists say */
	CHECK(!sec_app_visible("files"));
	CHECK(!sec_app_visible("retroarch"));
	CHECK(!sec_app_visible("pcsx4all"));
	CHECK(sec_app_visible("mupen64"));	/* the block list is empty */

	/* allowed in allow mode: the rule stands, the refusal wins */
	CHECK(sec_mode_set(SEC_MODE_ALLOW) == SEC_OK);
	CHECK(sec_app_set("retroarch", 1) == SEC_OK);
	CHECK(sec_app_rule("retroarch"));
	CHECK(!sec_app_visible("retroarch"));
	CHECK(!sec_app_visible("pcsx4all"));	/* not allowed: hidden too */
	CHECK(sec_app_set("files", 1) == SEC_OK);
	CHECK(!sec_app_visible("files"));	/* allowed: the refusal wins */
	CHECK(sec_app_set("mupen64", 1) == SEC_OK);
	CHECK(sec_app_visible("mupen64"));

	/* leaving child mode brings all of it back; the rules stay */
	CHECK(sec_child_set(0) == SEC_OK);
	CHECK(sec_app_visible("retroarch"));	/* allowed: shows */
	CHECK(sec_app_visible("pcsx4all"));	/* the block list is empty */
	CHECK(sec_app_rule("retroarch"));	/* the rule survived */
}

/* no allowance in force: no counting and no card write at all */
static void test_play_no_limit(void)
{
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	sec_play_start(0);
	play_for(0, 20, NULL);
	CHECK(sec_play_used_s() == 0);
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=") == NULL);
	sec_play_stop(20000);
	CHECK(sec_play_used_s() == 0);
	CHECK(!sec_limit_locked());
}

/* a used-up allowance locks the launch until the parent's "New day" */
static void test_limit_locked(void)
{
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(!sec_limit_locked());
	CHECK(sec_limit_set(30) == SEC_OK);
	CHECK(!sec_limit_locked());	/* child mode is off */
	CHECK(sec_child_set(1) == SEC_OK);
	CHECK(!sec_limit_locked());
	sec_play_start(0);
	play_for(0, 30 * 60, NULL);
	CHECK(sec_limit_locked());
	sec_play_stop(30 * 60 * 1000);
	CHECK(sec_limit_locked());
	/* the PIN alone does not lift it: only the parent's "New day" */
	CHECK(sec_verify_pin("1234") == SEC_OK);
	CHECK(sec_limit_locked());
	CHECK(sec_new_day() == SEC_OK);
	CHECK(!sec_limit_locked());
}

/* ------------------------------------------- time's up: save and resume */

/* the state file the emulator would write, in the child profile's folder */
static const char *state_path(void)
{
	static char path[256];

	snprintf(path, sizeof(path), "%s/game.%d.sav", WORKDIR,
		 X7EMU_LIMIT_SLOT);
	return path;
}

static void test_state_path(void)
{
	char path[128], path2[128], tiny[8];

	CHECK(X7EMU_LIMIT_SLOT == 10);
	CHECK(x7emu_state_path(path, sizeof(path),
			       "/share/saves-child/psx/states/game.%d.sav", 10) == 0);
	CHECK_STR(path, "/share/saves-child/psx/states/game.10.sav");
	CHECK(x7emu_state_path(path, sizeof(path), "/share/saves/a%%b%d", 3) == 0);
	CHECK_STR(path, "/share/saves/a%b3");
	CHECK(x7emu_state_path(path, sizeof(path),
			       "/tmp/x7-system/saves/snes/Mario %d.state", 10) == 0);
	CHECK_STR(path, "/tmp/x7-system/saves/snes/Mario 10.state");
	/* the file is untrusted (the emulator's, a port's code): a pattern
	 * with no %d would be any file; anything but the one %d and %% is
	 * refused, and so is a path outside the data partition, a "." or
	 * ".." part, a control character, a %d in a folder's name */
	{
		static const char *const bad[] = {
			"/x/y.state%d", "/share/saves/y.state", "a%%b%d",
			"share/saves/%d", "/share/saves/%d%d",
			"/share/saves/%s%d", "/share/saves/%n%d",
			"/share/saves/%x%d", "/share/saves/%5d", "/share/saves/%",
			"/share/saves/%%%", "/share/../boot/x7game/s%d",
			"/share/saves/./a%d", "/share/saves//a%d",
			"/share/saves/a%d/", "/share/saves/a\n%d",
			"/share/saves/a\x7f%d", "/share/sav%des/a",
			"/sharex/a%d", "/tmp/a%d", "/boot/x7game/security%d",
			"", NULL,
		};
		char lng[X7EMU_PATTERN_MAX + 8];
		int i;

		for (i = 0; bad[i]; i++) {
			CHECK(!x7emu_state_pattern_ok(bad[i]));
			CHECK(x7emu_state_path(path2, sizeof(path2), bad[i],
					       1) == -1);
		}
		CHECK(!x7emu_state_pattern_ok(NULL));
		/* bounded */
		memset(lng, 'a', sizeof(lng) - 1);
		lng[sizeof(lng) - 1] = 0;
		memcpy(lng, "/share/", 7);
		memcpy(lng + sizeof(lng) - 3, "%d", 2);
		CHECK(!x7emu_state_pattern_ok(lng));
		lng[X7EMU_PATTERN_MAX - 2] = '%';
		lng[X7EMU_PATTERN_MAX - 1] = 'd';
		lng[X7EMU_PATTERN_MAX] = 0;
		CHECK(x7emu_state_pattern_ok(lng));
		CHECK(x7emu_state_pattern_ok("/share/saves-child/ports/2048/2048.state%d"));
		/* where x7-launch keeps the states of a game in a folder of
		 * its system's: Resume and the Switcher read the emulator's
		 * own pattern, so they find them there */
		CHECK(x7emu_state_pattern_ok("/share/saves/.folders/snes/Favorites/Sonic.state%d"));
		CHECK(x7emu_state_pattern_ok("/share/saves-kid/.folders/psx/A/B/C/Game (Disc 1).state%d"));
		CHECK(!x7emu_state_pattern_ok("/share/saves/.folders/snes/../x.state%d"));
	}
	/* it will not cut a name short */
	CHECK(x7emu_state_path(tiny, sizeof(tiny), "/share/saves/%d.sav", 10) ==
	      -1);
	/* the playtime file's lines: no control character from the path */
	CHECK(sec_resume_note("snes", "a.smc", "/share/s/a\nchild=0") == -1);
	CHECK(sec_resume_note("sn\nes", "a.smc", "/share/s/a10") == -1);
}

/* the wait after SAVE_STATE_SLOT: confirmed, still waiting, timed out */
static void test_wait_state(void)
{
	long long t0 = 100000;

	unlink(state_path());
	CHECK(sec_wait_state(state_path(), t0, t0) == 0);
	CHECK(sec_wait_state(state_path(), t0, t0 + 4999) == 0);
	write_text(state_path(), "state");
	CHECK(sec_wait_state(state_path(), t0, t0 + 1) == 1);
	unlink(state_path());
	CHECK(sec_wait_state(state_path(), t0, t0 + 5000) == 2);
	CHECK(sec_wait_state(state_path(), t0, t0 + 9000) == 2);
}

/* the note and the one resume: matching game, other game, deleted file,
 * child mode off, and a restart */
static void test_resume_record(void)
{
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	unlink(state_path());
	CHECK(!sec_resume_pending("nes", "Mario.nes"));
	CHECK_STR(sec_resume_state(), "");
	CHECK(sec_resume_done("nes", "Mario.nes") == 0);

	/* the limit's save confirmed: recorded for this game */
	write_text(state_path(), "state");
	CHECK(sec_resume_note("nes", "Mario.nes", state_path()) == 0);
	CHECK(sec_resume_pending("nes", "Mario.nes"));
	CHECK_STR(sec_resume_state(), state_path());
	/* another game in the same session is not resumed */
	CHECK(!sec_resume_pending("snes", "Zelda.sfc"));
	/* and it is still pending after a restart */
	CHECK(sec_init() == 0);
	CHECK(sec_resume_pending("nes", "Mario.nes"));
	CHECK_STR(sec_resume_state(), state_path());
	/* loaded once: never again */
	CHECK(sec_resume_done("nes", "Mario.nes") == 1);
	CHECK(!sec_resume_pending("nes", "Mario.nes"));
	CHECK(sec_init() == 0);
	CHECK(!sec_resume_pending("nes", "Mario.nes"));

	/* the parent deleted the state: the record goes with it */
	write_text(state_path(), "state");
	CHECK(sec_resume_note("nes", "Mario.nes", state_path()) == 0);
	unlink(state_path());
	CHECK(!sec_resume_pending("nes", "Mario.nes"));
	CHECK_STR(sec_resume_state(), "");
	CHECK(sec_init() == 0);
	CHECK_STR(sec_resume_state(), "");

	/* child mode off: no resume; back on: the same note is not lost by
	 * the parent's own session */
	write_text(state_path(), "state");
	CHECK(sec_resume_note("nes", "Mario.nes", state_path()) == 0);
	CHECK(sec_child_set(0) == SEC_OK);
	CHECK(!sec_resume_pending("nes", "Mario.nes"));
	CHECK(sec_init() == 0);
	CHECK(!sec_resume_pending("nes", "Mario.nes"));
	CHECK(sec_child_set(1) == SEC_OK);
	CHECK(sec_resume_pending("nes", "Mario.nes"));
	CHECK(sec_resume_done("nes", "Mario.nes") == 1);
	unlink(state_path());
}

/* The frontend's whole sequence, with a fake emulator: the old file is
 * removed, the save is asked for, the file appears and the exit happens at
 * the banner's 2 s (not before); a save that never lands still exits at the
 * 5 s wait. */
static void test_limit_sequence(void)
{
	long long t0 = 5000, quit = -1, t;
	int waited_confirmed = 0, waited_timeout = 0;

	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	CHECK(sec_limit_set(1) == SEC_OK);
	sec_play_start(0);
	CHECK(sec_play_tick(60000) == SEC_OVER);
	sec_play_stop(60001);

	/* the emulator writes the state 700 ms after the command */
	unlink(state_path());
	for (t = t0; t <= t0 + 6000 && quit < 0; t += 500) {
		if (t == t0 + 500)
			write_text(state_path(), "state");
		switch (sec_wait_state(state_path(), t0, t)) {
		case 1:
			waited_confirmed = 1;
			if (t - t0 >= SEC_LIMIT_BANNER_MS)
				quit = t;
			break;
		case 2:
			waited_timeout = 1;
			quit = t;
			break;
		}
	}
	CHECK(waited_confirmed);
	CHECK(!waited_timeout);
	CHECK(quit == t0 + 2000);	/* the banner's time, then out */

	/* a save that never reaches the card: out at the wait's end */
	unlink(state_path());
	quit = -1;
	waited_timeout = 0;
	for (t = t0; t <= t0 + 7000 && quit < 0; t += 500) {
		if (sec_wait_state(state_path(), t0, t) == 2) {
			waited_timeout = 1;
			quit = t;
		}
	}
	CHECK(waited_timeout);
	CHECK(quit == t0 + SEC_STATE_WAIT_MS);
	/* a timed-out save leaves nothing to resume */
	CHECK(!sec_resume_pending("nes", "Mario.nes"));
}

/* S00x7boot's marker and the files are read once at start-up: a card that
 * hiccups must not lock the console (run-tests.sh wraps open()) */
extern int fault_opens;		/* the security file's next opens fail */
extern int fault_reads;		/* ... or open, and then fail to read */

static void test_read_retry(void)
{
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	fault_opens = 2;
	CHECK(sec_init() == 0);
	CHECK(!sec_unreadable());
	CHECK(sec_verify_pin("1234") == SEC_OK);
	fault_reads = 2;
	CHECK(sec_init() == 0);
	CHECK(!sec_unreadable());
	fault_opens = 1000;	/* a card that stays bad: locked */
	CHECK(sec_init() == -1);
	CHECK(sec_unreadable());
	fault_opens = 0;
}

/* a PIN line that holds: everything a whole file has */
static void whole_text(char *dst, size_t n, const char *extra)
{
	char hash[65];

	hex_of("4321", "ffeeddccbbaa99887766554433221100", 1000, hash);
	snprintf(dst, n, "version=1\npin_len=4\npin_iters=1000\n"
		 "pin_salt=ffeeddccbbaa99887766554433221100\n"
		 "pin_hash=%s\n%sboot_lock=1\nlimit_min=0\n", hash, extra);
}

/* a file nothing can be made of is unreadable - unless the temp file beside
 * it is a whole copy, which then takes its place */
static void test_bad_file_and_tmp(void)
{
	static const char *const bad[] = {
		"", "pin_len=4\n", "pin_iters=1000\n", "version=1\npin_len=4\npin_ha",
		"pin_salt=ffeeddccbbaa99887766554433221100\n", "pin_hash=zz\n",
	};
	char good[700], tmp[600];
	size_t i;

	sec_tmp(tmp, sizeof(tmp));
	whole_text(good, sizeof(good), "child=1\n");
	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		fresh();
		write_text(SEC_FILE, bad[i]);
		CHECK(sec_init() == -1);
		CHECK(sec_unreadable());
		CHECK(sec_pin_set());
		CHECK(!sec_test_writable());

		write_text(tmp, good);		/* a whole copy */
		CHECK(sec_init() == 0);
		CHECK(!sec_unreadable());
		CHECK(sec_child_on());
		CHECK(sec_verify_pin("4321") == SEC_OK);
		CHECK_STR(slurp(SEC_FILE), good);
		CHECK(access(tmp, F_OK) != 0);

		write_text(SEC_FILE, bad[i]);	/* a cut one is not used */
		write_text(tmp, "version=1\nfail=0\n");
		CHECK(sec_init() == -1);
		CHECK(sec_unreadable());
		CHECK(access(tmp, F_OK) == 0);	/* and not dropped */
		unlink(tmp);
	}
	/* a copy without a PIN never replaces a file that speaks of one */
	fresh();
	write_text(SEC_FILE, "pin_len=4\n");
	write_text(tmp, "version=1\nchild=0\nlimit_min=0\n");
	CHECK(sec_init() == -1);
	CHECK(sec_unreadable());
	/* but it does replace an empty one */
	write_text(SEC_FILE, "");
	CHECK(sec_init() == 0);
	CHECK(!sec_pin_set());
	unlink(tmp);

	/* the very first save, never finished: there was no file and so no
	 * PIN before it - nobody is locked out */
	{
		static const char *const cut[] = {
			"", "version=1\npin_len=4\n", "pin_hash=00",
		};

		for (i = 0; i < sizeof(cut) / sizeof(cut[0]); i++) {
			fresh();
			write_text(tmp, cut[i]);
			CHECK(sec_init() == 0);
			CHECK(!sec_unreadable());
			CHECK(!sec_pin_set());
			CHECK(access(tmp, F_OK) != 0);
			CHECK(access(SEC_FILE, F_OK) != 0);
		}
	}
}

/* what this and the older builds write without a PIN locks nobody out: no
 * file (a fresh card), a file with no pin_ line (lists or a limit set; the
 * PIN removed) */
static void test_no_pin_never_locks(void)
{
	static const char *const ok[] = {
		"version=1\nfail=0\nfail_until=0\nchild=0\nmode=block\n"
		"boot_lock=0\nlimit_min=0\n",
		"version=1\nfail=0\nfail_until=0\nchild=0\nmode=allow\n"
		"boot_lock=0\nlimit_min=60\nallow_sys=nes\n",
	};
	size_t i;

	for (i = 0; i < sizeof(ok) / sizeof(ok[0]); i++) {
		fresh();
		write_text(SEC_FILE, ok[i]);
		CHECK(sec_init() == 0);
		CHECK(!sec_pin_set());
		CHECK(!sec_boot_lock());
		CHECK(sec_test_writable());
	}
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_remove_pin() == SEC_OK);
	CHECK(strstr(slurp(SEC_FILE), "pin_") == NULL);
	CHECK(sec_init() == 0);
	CHECK(!sec_pin_set());
}

/* one flag per file: a damaged one does not stop the other being written */
static void test_writable_per_file(void)
{
	FILE *f;
	long long t;

	/* the security file damaged (its PIN salvaged): play still counts
	 * on the card, or every restart would give the allowance back */
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_limit_set(10) == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	f = fopen(SEC_FILE, "ab");
	CHECK(f != NULL);
	if (f) {
		fputc(0, f);
		fclose(f);
	}
	CHECK(sec_init() == -1);
	CHECK(!sec_test_writable());
	sec_play_start(0);
	t = play_for(0, 120, NULL);
	sec_play_stop(t);
	CHECK(strstr(slurp(SEC_USAGE_FILE), "played_s=120") != NULL);

	/* and the other way: a damaged playtime file, the settings save */
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	write_text(SEC_USAGE_FILE, "junk\n");
	CHECK(sec_init() == -1);
	CHECK(sec_boot_lock_set(0) == SEC_OK);
	CHECK(sec_system_set("psx", 0) == SEC_OK);
}

/* a child= value that is there and is no number is child mode, as
 * x7-childmode and x7-remoted read it */
static void test_child_bad_value(void)
{
	static const char *const on[] = {
		"child=abc\n", "child=0 # off\n", "child=0x\n",
		"child=99999999999999999999\n", "child=0\nchild=yes\n",
	};
	static const char *const off[] = {
		"child=0\n", "child=\n", "child= \n", "child=0\nchild=\n",
	};
	char text[700];
	size_t i;

	for (i = 0; i < sizeof(on) / sizeof(on[0]); i++) {
		fresh();
		whole_text(text, sizeof(text), on[i]);
		write_text(SEC_FILE, text);
		CHECK(sec_init() == 0);
		CHECK(sec_child_on());
	}
	for (i = 0; i < sizeof(off) / sizeof(off[0]); i++) {
		fresh();
		whole_text(text, sizeof(text), off[i]);
		write_text(SEC_FILE, text);
		CHECK(sec_init() == 0);
		CHECK(!sec_child_on());
	}
}

/* Allow mode's two lists full: the switch that could not be taken in says
 * it was not saved, and leaves both lists as they were */
static void test_allow_list_full(void)
{
	FILE *f;
	int i;

	fresh();
	f = fopen(SEC_FILE, "we");
	CHECK(f != NULL);
	if (!f)
		return;
	fprintf(f, "version=1\nchild=0\nmode=allow\n");
	for (i = 0; i < 4096; i++)
		fprintf(f, "allow_game=nes/g%d\n", i);
	fprintf(f, "allow_hide_game=nes/new\n");
	for (i = 0; i < 4095; i++)
		fprintf(f, "allow_hide_game=snes/h%d\n", i);
	fprintf(f, "allow_sys=gb\n");
	fclose(f);
	CHECK(sec_init() == 0);
	CHECK(sec_game_set("nes", "new", 1) == SEC_IO);
	CHECK(sec_list_count(SEC_LIST_GAME) == 4096);
	CHECK(sec_list_count(SEC_LIST_GAME_HIDDEN) == 4096);
	CHECK(sec_game_set("gb", "x", 0) == SEC_IO);	/* the hide list */
	CHECK(sec_list_count(SEC_LIST_GAME_HIDDEN) == 4096);
}

/* The child's favorites full, and a list that is full under one: what does
 * not fit is said, and nothing of it stays */
static void test_fav_list_full(void)
{
	FILE *f;
	int i;

	fresh();
	f = fopen(SEC_FILE, "we");
	CHECK(f != NULL);
	if (!f)
		return;
	fprintf(f, "version=1\nchild=0\nmode=block\n");
	for (i = 0; i < 4096; i++)
		fprintf(f, "block_game=nes/g%d\n", i);
	for (i = 0; i < 4096; i++)
		fprintf(f, "fav_game=snes/f%d\n", i);
	fclose(f);
	CHECK(sec_init() == 0);
	CHECK(sec_list_count(SEC_LIST_FAV) == 4096);
	CHECK(sec_game_fav_set("snes", "new", 1) == -1);
	CHECK(sec_list_count(SEC_LIST_FAV) == 4096);
	CHECK(!sec_game_fav("snes", "new"));
	/* its block does not fit: the game stays on, and marked */
	CHECK(sec_game_set("snes", "f7", 0) == -1);
	CHECK(sec_game_fav("snes", "f7"));
	CHECK(sec_game_rule("snes", "f7"));
	CHECK(sec_list_count(SEC_LIST_GAME) == 4096);
	/* one goes, one comes */
	CHECK(sec_game_fav_set("snes", "f7", 0) == SEC_OK);
	CHECK(sec_game_fav_set("snes", "new", 1) == SEC_OK);
	CHECK(sec_init() == 0);
	CHECK(sec_game_fav("snes", "new"));
	CHECK(!sec_game_fav("snes", "f7"));
	CHECK(sec_list_count(SEC_LIST_FAV) == 4096);
}

/* A save stays below 1 MiB: a file of that size reads as damaged, and the
 * console would be locked at the next start */
static void test_file_bound(void)
{
	const long max = 1024 * 1024;
	char pad[260], name[260];
	struct stat st;
	FILE *f;
	long n;
	int i;

	fresh();
	memset(pad, 'x', sizeof(pad));
	pad[200] = 0;
	f = fopen(SEC_FILE, "we");
	CHECK(f != NULL);
	if (!f)
		return;
	fprintf(f, "version=1\nchild=0\nmode=block\n");
	for (i = 0; i < 4096; i++)
		fprintf(f, "block_game=nes/%04d%s\n", i, pad);
	for (i = 0; i < 600; i++)
		fprintf(f, "allow_game=nes/%04d%s\n", i, pad);
	CHECK(fclose(f) == 0);
	CHECK(sec_init() == 0);
	/* filled up to where one more name ends the file at the bound */
	CHECK(sec_game_fav_set("snes", "a", 1) == SEC_OK);
	for (i = 0;; i++) {
		CHECK(stat(SEC_FILE, &st) == 0);
		n = max - st.st_size - (long)strlen("fav_game=snes/\n");
		if (n < 250 || i > 100)
			break;
		snprintf(name, sizeof(name), "%03d%s", i, pad);
		CHECK(sec_game_fav_set("snes", name, 1) == SEC_OK);
	}
	CHECK(n > 1 && n < 250);
	if (n <= 1 || n >= 250)
		return;
	memset(name, 'y', sizeof(name));
	name[n] = 0;
	i = sec_list_count(SEC_LIST_FAV);
	CHECK(sec_game_fav_set("snes", name, 1) == SEC_IO);
	CHECK(!sec_game_fav("snes", name));
	CHECK(sec_list_count(SEC_LIST_FAV) == i);
	name[n - 1] = 0;
	CHECK(sec_game_fav_set("snes", name, 1) == SEC_OK);
	CHECK(stat(SEC_FILE, &st) == 0 && st.st_size == max - 1);
	CHECK(sec_init() == 0);
	CHECK(sec_game_fav("snes", name));
	CHECK(sec_list_count(SEC_LIST_GAME) == 4096);
}

/* len bytes as the whole file (NULs and all) */
static void write_bytes(const char *path, const void *data, size_t len)
{
	FILE *f = fopen(path, "we");

	CHECK(f != NULL);
	if (f) {
		CHECK(fwrite(data, 1, len, f) == len);
		fclose(f);
	}
}

/* a file cut anywhere - in the lists too - is not read as a healthy one with
 * fewer blocks: the console writes version=2 and ends with end=1 */
static void test_cut_file(void)
{
	static char whole[8192];
	char tmp[600];
	size_t len, n;

	sec_tmp(tmp, sizeof(tmp));
	fresh();
	CHECK(sec_set_pin("1234") == SEC_OK);
	CHECK(sec_system_set("psx", 0) == SEC_OK);
	CHECK(sec_game_set("nes", "a.nes", 0) == SEC_OK);
	CHECK(sec_game_fav_set("nes", "b.nes", 1) == SEC_OK);
	CHECK(sec_app_set("demo", 0) == SEC_OK);
	CHECK(sec_child_set(1) == SEC_OK);
	snprintf(whole, sizeof(whole), "%s", slurp(SEC_FILE));
	len = strlen(whole);
	CHECK(!strncmp(whole, "version=2\nhas_end=1\n", 20));
	CHECK(len > 6 && !strcmp(whole + len - 6, "end=1\n"));

	for (n = 0; n + 1 < len; n++) {
		write_bytes(SEC_FILE, whole, n);
		if (sec_init() != -1 || !sec_unreadable()) {
			printf("FAIL line %d: cut at byte %zu is read\n",
			       __LINE__, n);
			fails++;
			break;
		}
	}
	/* only the last line break gone: nothing is missing */
	write_bytes(SEC_FILE, whole, len - 1);
	CHECK(sec_init() == 0);
	CHECK(!sec_game_visible("nes", "a.nes"));

	/* a whole temp file takes a cut one's place */
	write_bytes(SEC_FILE, whole, len - 12);
	write_text(tmp, whole);
	CHECK(sec_init() == 0);
	CHECK(!sec_app_visible("demo"));
	CHECK_STR(slurp(SEC_FILE), whole);

	/* a cut one does not */
	write_bytes(SEC_FILE, whole, len - 12);
	write_bytes(tmp, whole, len - 8);
	CHECK(sec_init() == -1);
	CHECK(sec_unreadable());
	unlink(tmp);

	/* a cut first save (no file yet): never finished, no lock */
	unlink(SEC_FILE);
	write_bytes(tmp, whole, len - 8);
	CHECK(sec_init() == 0);
	CHECK(!sec_pin_set());
	CHECK(access(tmp, F_OK) != 0);
}

/* rc1's and rc2's files have no end=1 and stay valid: not rewritten at the
 * start, upgraded by the next save. So is a version 2 file they saved after
 * a rollback (they keep version= and drop the keys they do not know) */
static void test_old_format(void)
{
	static const char *const ver[] = { "1", "2" };
	char old[900], text[700];
	size_t i;

	for (i = 0; i < 2; i++) {
		fresh();
		whole_text(text, sizeof(text), "child=1\nmode=block\n");
		snprintf(old, sizeof(old), "version=%s\n%sblock_sys=psx\n",
			 ver[i], text + sizeof("version=1\n") - 1);
		write_text(SEC_FILE, old);
		CHECK(sec_init() == 0);
		CHECK(sec_child_on());
		CHECK(!sec_system_visible("psx"));
		CHECK_STR(slurp(SEC_FILE), old);
		CHECK(sec_system_set("nes", 0) == SEC_OK);
		CHECK(!strncmp(slurp(SEC_FILE), "version=2\nhas_end=1\n", 20));
		CHECK(strstr(slurp(SEC_FILE), "\nblock_sys=psx\n") != NULL);
		CHECK(strstr(slurp(SEC_FILE), "\nblock_sys=nes\nend=1\n") != NULL);
	}
}

/* no PIN and no child= line: every build writes child=, so this is not a
 * file of the console's */
static void test_no_pin_no_child(void)
{
	static const char *const bad[] = {
		"version=1\n", "junk\n", "\n",
		"version=1\nmode=allow\nlimit_min=0\nallow_sys=nes\n",
		"version=1\nChild=0\n",
	};
	size_t i;

	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		fresh();
		write_text(SEC_FILE, bad[i]);
		CHECK(sec_init() == -1);
		CHECK(sec_unreadable());
	}
	fresh();
	write_text(SEC_FILE, "child=0\n");
	CHECK(sec_init() == 0);
	CHECK(!sec_pin_set());
}

/* a NUL does not end the reading: the lines after it load, and the save
 * that repairs the file keeps them */
static void test_nul_keeps_rest(void)
{
	static const char rest[] = "block_sys=nes\n\0\0block_sys=psx\n"
		"block_sys=snes\n";
	char text[700], file[900];
	size_t n;

	fresh();
	whole_text(text, sizeof(text), "child=1\nmode=block\n");
	n = strlen(text);
	memcpy(file, text, n);
	memcpy(file + n, rest, sizeof(rest) - 1);
	write_bytes(SEC_FILE, file, n + sizeof(rest) - 1);
	CHECK(sec_init() == -1);
	CHECK(sec_list_count(SEC_LIST_SYS) == 3);
	CHECK(sec_verify_pin("4321") == SEC_OK);
	CHECK(sec_system_set("gb", 0) == SEC_OK);
	CHECK(sec_init() == 0);
	CHECK(sec_list_count(SEC_LIST_SYS) == 4);
}

int main(void)
{
	/* NOON is from mktime, which cannot be a constant initialiser */
	NOON = mk(2026, 12, 9, 12, 0, 0);
	sec_clock_override(NOON);

	test_sha256();
	test_hmac();
	test_pbkdf2();
	test_pbkdf2_blocks();
	test_pin();
	test_pin_iters_kept();
	test_boot_lock();
	test_pin_damaged();
	test_pin_len_known();
	test_tries_saved();
	test_pin_line_damaged();
	test_pin_iters_capped();
	test_attempts();
	test_attempts_relaunch();
	test_attempts_two_programs();
	test_cool_survives_restart();
	test_wait_cap();
	test_wrong_tries_saved();
	test_child_set_rollback();
	test_setter_rollback();
	test_remove_pin_rollback();
	test_verify_saves_only_on_change();
	test_block_mode();
	test_allow_mode();
	test_parent_entries();
	test_list_remove();
	test_favorites();
	test_child_needs_pin();
	test_save_profile();
	test_play_limit();
	test_play_flush();
	test_lock_survives_restart();
	test_play_hold();
	test_flush_count();
	test_flush_only_on_change();
	test_play_event_flush();
	test_play_tick_cap();
	test_play_no_limit();
	test_limit_locked();
	test_idle_pause();
	test_idle_warning_limit();
	test_new_day();
	test_state_path();
	test_wait_state();
	test_resume_record();
	test_limit_sequence();
	test_usage_damaged();
	test_usage_unreadable();
	test_boot_unmounted();
	test_readonly();
	test_unreadable();
	test_crlf();
	test_big_list();
	test_nul_salvage();
	test_tmp_fallback();
	test_never_child_apps();
	test_read_retry();
	test_bad_file_and_tmp();
	test_no_pin_never_locks();
	test_writable_per_file();
	test_child_bad_value();
	test_allow_list_full();
	test_fav_list_full();
	test_file_bound();
	test_cut_file();
	test_old_format();
	test_no_pin_no_child();
	test_nul_keeps_rest();

	if (fails) {
		printf("FAILED: %d check(s)\n", fails);
		return 1;
	}
	printf("all checks passed\n");
	return 0;
}

/* alsacfgtest - check X7 Game's ALSA configuration with the host's alsa-lib.
 *
 *   alsacfgtest table FILE    the mono route's four 0.5 ttable entries and
 *                             the default's route slave are in FILE
 *   alsacfgtest open FILE ok  ALSA_CONFIG_PATH=FILE opens "default" (with
 *   alsacfgtest open FILE bad a null slave in place of the card); "bad"
 *                             expects the open to fail, which proves a
 *                             /run override was actually loaded
 *   alsacfgtest pcm FILE      as "ok", and 16-bit stereo at 48 kHz is
 *                             accepted unchanged (no expensive conversion)
 *   alsacfgtest broken FILE   a syntactically malformed /run override
 *                             makes alsa-lib discard the whole config, so
 *                             "default" does NOT open: "errors false" only
 *                             ignores a missing file, not a broken one
 *
 * Each mode runs in its own process: alsa-lib caches the config tree, so
 * changing ALSA_CONFIG_PATH inside one process would not test both files.
 */
#define _GNU_SOURCE
#include <alsa/asoundlib.h>
#include <alsa/conf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;

static void ck(const char *what, int ok)
{
	printf("%s: ALSA: %s\n", ok ? "ok" : "FAIL", what);
	if (!ok)
		fails++;
}

static int table(const char *path)
{
	static char buf[65536];
	static const char *const names[] = {
		"pcm.x7-route-mono.ttable.0.0", "pcm.x7-route-mono.ttable.0.1",
		"pcm.x7-route-mono.ttable.1.0", "pcm.x7-route-mono.ttable.1.1",
		"pcm.default.slave.pcm"
	};
	snd_config_t *cfg = NULL, *node;
	const char *s;
	double r;
	FILE *f;
	size_t n;
	int i, e;

	f = fopen(path, "rb");
	if (!f) {
		perror(path);
		return 1;
	}
	n = fread(buf, 1, sizeof(buf) - 1, f);
	fclose(f);
	buf[n] = 0;
	e = snd_config_load_string(&cfg, buf, n);
	ck("the shipped asound.conf parses", e == 0);
	if (e < 0)
		return 1;
	for (i = 0; i < 4; i++) {
		e = snd_config_search(cfg, names[i], &node);
		if (!e)
			e = snd_config_get_ireal(node, &r);
		ck(names[i], !e && r == 0.5);
	}
	e = snd_config_search(cfg, names[4], &node);
	if (!e)
		e = snd_config_get_string(node, &s);
	ck("default goes through the mono route", !e && !strcmp(s, "x7-route-mono"));
	return 0;
}

static int openpcm(const char *path, const char *want, int params)
{
	snd_pcm_t *pcm = NULL;
	snd_pcm_hw_params_t *hw = NULL;
	int e, ok;

	setenv("ALSA_CONFIG_PATH", path, 1);
	e = snd_pcm_open(&pcm, "default", SND_PCM_STREAM_PLAYBACK, 0);
	ok = !strcmp(want, "ok") ? e == 0 : e < 0;
	ck(!strcmp(want, "ok") ? "default opens (mono fallback)" :
	   "a /run override with an unknown slave fails: the file was loaded",
	   ok);
	if (e < 0 || !params)
		goto out;
	e = snd_pcm_hw_params_malloc(&hw);
	if (e < 0)
		goto out;
	e = snd_pcm_hw_params_any(pcm, hw);
	if (!e)
		e = snd_pcm_hw_params_set_access(pcm, hw,
						 SND_PCM_ACCESS_RW_INTERLEAVED);
	if (!e)
		e = snd_pcm_hw_params_set_format(pcm, hw, SND_PCM_FORMAT_S16_LE);
	if (!e)
		e = snd_pcm_hw_params_set_channels(pcm, hw, 2);
	{
		unsigned rate = 48000;

		if (!e)
			e = snd_pcm_hw_params_set_rate_near(pcm, hw, &rate, 0);
		ck("48 kHz was taken as asked", !e && rate == 48000);
	}
	if (!e)
		e = snd_pcm_hw_params(pcm, hw);
	ck("16-bit stereo is accepted unchanged (integer path)", e == 0);
out:
	if (hw)
		snd_pcm_hw_params_free(hw);
	if (pcm)
		snd_pcm_close(pcm);
	return 0;
}

int main(int argc, char **argv)
{
	if (argc < 3) {
		fprintf(stderr, "usage: alsacfgtest table FILE | open FILE ok|bad | pcm FILE | broken FILE\n");
		return 2;
	}
	if (!strcmp(argv[1], "table"))
		table(argv[2]);
	else if (!strcmp(argv[1], "open"))
		openpcm(argv[2], argv[3], 0);
	else if (!strcmp(argv[1], "pcm"))
		openpcm(argv[2], "ok", 1);
	else if (!strcmp(argv[1], "broken")) {
		setenv("ALSA_CONFIG_PATH", argv[2], 1);
		{
			snd_pcm_t *pcm = NULL;
			int e = snd_pcm_open(&pcm, "default",
					     SND_PCM_STREAM_PLAYBACK, 0);

			/* Documented, not a regression: only a MISSING file is
			 * skipped by errors false. This is why both writers
			 * rename a complete file and S30x7audio repairs one
			 * at every boot. */
			ck("a malformed override drops the config (no fallback)",
			   e < 0);
			if (!e)
				snd_pcm_close(pcm);
		}
	} else
		return 2;
	printf("== alsacfgtest: %s ==\n", fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
}

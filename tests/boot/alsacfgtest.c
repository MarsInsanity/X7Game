/* alsacfgtest - check X7 Game's ALSA configuration with the host's alsa-lib.
 *
 *   alsacfgtest table FILE    in FILE the mono device is X7's plugin
 *                             (type x7mono) on the card, with no route
 *                             table, and the default plays through it
 *   alsacfgtest mix FILE OUT  20000 frames written to "default" arrive in
 *                             OUT (FILE makes the card a file) as
 *                             (L+R)/2 on both channels, rounded down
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
	static const char *const names[][2] = {
		{ "pcm.x7-route-mono.type", "x7mono" },
		{ "pcm.x7-route-mono.slave.pcm", "hw:0,0" },
		{ "pcm.default.type", "plug" },
		{ "pcm.default.slave.pcm", "x7-route-mono" },
	};
	snd_config_t *cfg = NULL, *node;
	const char *s;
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
		char what[96];

		e = snd_config_search(cfg, names[i][0], &node);
		if (!e)
			e = snd_config_get_string(node, &s);
		snprintf(what, sizeof(what), "%s is %s", names[i][0], names[i][1]);
		ck(what, !e && !strcmp(s, names[i][1]));
	}
	ck("no route table is left on the mono device",
	   snd_config_search(cfg, "pcm.x7-route-mono.ttable", &node) < 0);
	return 0;
}

/* what the mono device gives the card: every frame, as (L+R)/2 on both
 * channels. The writes have every length from 1 to 997 frames, so the
 * plugin starts at many offsets of its buffers. */
static int mix(const char *path, const char *out)
{
	enum { N = 20000 };
	static const short edge[] = { -32768, -32767, -1, 0, 1, 32766, 32767 };
	static short in[N * 2], got[N * 2];
	snd_pcm_t *pcm = NULL;
	unsigned seed = 7;
	int i, j, n = 0, e, bad = 0;
	FILE *f;

	for (i = 0; i < 7; i++)
		for (j = 0; j < 7; j++, n++) {
			in[2 * n] = edge[i];
			in[2 * n + 1] = edge[j];
		}
	for (; n < N; n++) {
		seed = seed * 1103515245u + 12345u;
		in[2 * n] = (short)(seed >> 16);
		seed = seed * 1103515245u + 12345u;
		in[2 * n + 1] = (short)(seed >> 16);
	}
	remove(out);
	setenv("ALSA_CONFIG_PATH", path, 1);
	e = snd_pcm_open(&pcm, "default", SND_PCM_STREAM_PLAYBACK, 0);
	ck("default opens, with a file as the card", e == 0);
	if (e < 0)
		return 1;
	e = snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16, SND_PCM_ACCESS_RW_INTERLEAVED,
			       2, 44100, 0, 100000);
	ck("16-bit stereo at 44.1 kHz is taken", e == 0);
	for (i = 0; !e && i < N; ) {
		int want = 1 + i % 997;
		snd_pcm_sframes_t w;

		if (want > N - i)
			want = N - i;
		w = snd_pcm_writei(pcm, in + 2 * i, want);
		if (w < 0)
			w = snd_pcm_recover(pcm, w, 1);
		if (w < 0)
			e = w;
		else
			i += w;
	}
	ck("every frame was written", !e && i == N);
	snd_pcm_drain(pcm);
	snd_pcm_close(pcm);
	f = fopen(out, "rb");
	n = f ? (int)fread(got, 4, N, f) : 0;
	if (f)
		fclose(f);
	ck("the card got every frame", n == N);
	for (i = 0; i < n; i++) {
		short m = (in[2 * i] + in[2 * i + 1]) >> 1;

		if (got[2 * i] != m || got[2 * i + 1] != m)
			bad++;
	}
	ck("left and right are both (L+R)/2, rounded down", n == N && !bad);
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
	ck("16-bit stereo is accepted unchanged (no conversion)", e == 0);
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
		fprintf(stderr, "usage: alsacfgtest table FILE | mix FILE OUT | open FILE ok|bad | pcm FILE | broken FILE\n");
		return 2;
	}
	if (!strcmp(argv[1], "table"))
		table(argv[2]);
	else if (!strcmp(argv[1], "mix") && argc > 3)
		mix(argv[2], argv[3]);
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

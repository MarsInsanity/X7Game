/* shelltest - a .x7s console with a glass shell (the Ports R36S) as
 * scene.c reads it and as x7s_shell() recolours it:
 *
 *   shelltest F.x7s
 *
 * prints the console's and the media's triangles by material ("console
 * glass 4 <n>", "console glow <n>", "console solid <n>", the same for the
 * media) for glassshell.sh to hold to the OBJ files, then checks
 * x7s_shell(): exactly the triangles packed as glass take a colourway,
 * see-through (opacity 1..7) or solid (8), back and forth, the rest
 * untouched, the same colourway again a no-op, a mesh without glass left
 * as it is. "ok: ..." / "FAIL: ..." lines; exit 1 on a failure.
 *
 * Built with -fsanitize=address,undefined against scene.c (included) and
 * binreader.c (included: the reader scene.c parses with). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "scene.c"
#include "binreader.c"

static int fails;

static void ck(int ok, const char *what)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", what);
	fails += !ok;
}

static void census(const char *name, const struct x7_mesh *m)
{
	int glass[8] = { 0 }, glow = 0, solid = 0, i, a;

	for (i = 0; i < m->ntris; i++) {
		uint8_t f = m->t[i].flags;

		if (f & X7_TRI_GLASS)
			glass[X7_TRI_ALPHA(f)]++;
		else if (f & X7_TRI_GLOW)
			glow++;
		else
			solid++;
	}
	for (a = 0; a < 8; a++)
		if (glass[a])
			printf("%s glass %d %d\n", name, a, glass[a]);
	printf("%s glow %d\n%s solid %d\n%s nshell %d\n", name, glow, name,
	       solid, name, m->nshell);
}

/* every shell triangle in colour c at opacity n (8: solid), every other
 * triangle as in the copy taken before */
static int shell_is(const struct x7_mesh *m, const struct x7_tri *was,
		    uint16_t c, int n)
{
	int i;

	for (i = 0; i < m->ntris; i++) {
		const struct x7_tri *t = &m->t[i];

		if (!t->glass0) {
			if (memcmp(t, &was[i], sizeof(*t)))
				return 0;
			continue;
		}
		if (t->color != c)
			return 0;
		if (n >= 8 && (t->flags & (X7_TRI_GLASS | X7_TRI_ALPHA_MASK)))
			return 0;
		if (n < 8 && (!(t->flags & X7_TRI_GLASS) ||
			      X7_TRI_ALPHA(t->flags) != n))
			return 0;
		/* the other bits as packed (image, shell, glow) */
		if ((t->flags & ~(X7_TRI_GLASS | X7_TRI_ALPHA_MASK)) !=
		    (was[i].flags & ~(X7_TRI_GLASS | X7_TRI_ALPHA_MASK)))
			return 0;
	}
	return 1;
}

int main(int argc, char **argv)
{
	struct x7_system s;
	struct x7_tri *was, *media;
	struct x7_mesh *m;
	uint32_t key;

	if (argc != 2 || x7s_load(argv[1], &s)) {
		fprintf(stderr, "usage: shelltest F.x7s (or it does not load)\n");
		return 2;
	}
	census("console", &s.console);
	census("media", &s.media);
	m = &s.console;
	was = malloc((size_t)m->ntris * sizeof(*was));
	media = malloc((size_t)s.media.ntris * sizeof(*media));
	if (!was || !media)
		return 2;
	memcpy(was, m->t, (size_t)m->ntris * sizeof(*was));
	memcpy(media, s.media.t, (size_t)s.media.ntris * sizeof(*media));
	ck(m->nshell > 0 && m->shell_key == 0,
	   "the console's glass is its shell (glass0), as packed (key 0)");

	x7s_shell(m, 0xF6AA, 4);
	ck(shell_is(m, was, 0xF6AA, 4),
	   "a transparent colourway: the shell in its colour at 4/8, the rest "
	   "untouched");
	key = m->shell_key;
	x7s_shell(m, 0xF6AA, 4);
	ck(m->shell_key == key && shell_is(m, was, 0xF6AA, 4),
	   "the same colourway again: nothing changes");
	x7s_shell(m, 0xFEA8, 8);
	ck(shell_is(m, was, 0xFEA8, 8),
	   "an opaque colourway: the shell solid (no glass bit, no opacity)");
	x7s_shell(m, 0x2A78, 5);
	ck(shell_is(m, was, 0x2A78, 5),
	   "from opaque back to see-through (5/8): glass again");
	x7s_shell(m, 0x1234, 0);
	ck(shell_is(m, was, 0x1234, 1),
	   "an opacity below 1 is 1 (glass never vanishes)");
	x7s_shell(&s.media, 0xF800, 4);
	ck(s.media.nshell == 0 && s.media.shell_key == 0 &&
	   !memcmp(media, s.media.t, (size_t)s.media.ntris * sizeof(*media)),
	   "a mesh without glass (the media) is left as it is");
	free(was);
	free(media);
	x7s_free(&s);
	printf("shelltest: %s\n", fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
}

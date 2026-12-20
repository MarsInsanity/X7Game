/*
 * The keymap parser of TreeFrogUI's native ports, run against X7 Game's
 * keymap.txt: a faithful copy of the load_keymap() in
 *   ports/bad-onion/source/sf3500/joykey.c (14-32; key names 14-15)
 *   ports/blockdude/source/src/sf3500/joykey.cpp (19-31)
 *   ports/gweled/source/plat/joykey.cpp (18-30)
 *   ports/watercloset/source/sf3500/joykey.cpp (18-30)
 *   ports/sdlzombies/source/hw/joykey.c (17-29)
 * (TreeFrogUI_PortsCollection): fgets() a line, sscanf("%31[^=]=%d"),
 * match the key name, take bit >= 0 && bit < 32; anything else is skipped
 * and the compiled-in default stays. Prints the resulting table.
 */
#include <stdio.h>
#include <string.h>

enum {
	JK_LEFT, JK_RIGHT, JK_UP, JK_DOWN,
	JK_A, JK_B, JK_L1, JK_R1, JK_X, JK_Y,
	JK_START, JK_SELECT, JK_COUNT
};

static const char *key_names[JK_COUNT] = {
	"LEFT", "RIGHT", "UP", "DOWN", "A", "B", "L1", "R1", "X", "Y",
	"START", "SELECT"
};
/* the default the ports compile in (an older layout than cubevol's) */
static int key_bits[JK_COUNT] = { 7, 5, 2, 3, 13, 14, 10, 11, 12, 15, 1, 0 };

static int load_keymap(const char *path)
{
	FILE *f = fopen(path, "r");
	char line[64], name[32];
	int bit, i, hits = 0;

	if (!f)
		return -1;
	while (fgets(line, sizeof(line), f)) {
		if (sscanf(line, "%31[^=]=%d", name, &bit) != 2)
			continue;
		for (i = 0; i < JK_COUNT; i++)
			if (strcmp(name, key_names[i]) == 0 && bit >= 0 && bit < 32) {
				key_bits[i] = bit;
				hits++;
			}
	}
	fclose(f);
	return hits;
}

int main(int argc, char **argv)
{
	int hits;

	if (argc != 2) {
		fprintf(stderr, "usage: keymaptest KEYMAP\n");
		return 2;
	}
	hits = load_keymap(argv[1]);
	if (hits < 0) {
		perror(argv[1]);
		return 2;
	}
	printf("hits=%d\n", hits);
	for (int i = 0; i < JK_COUNT; i++)
		printf("%s=%d\n", key_names[i], key_bits[i]);
	return 0;
}

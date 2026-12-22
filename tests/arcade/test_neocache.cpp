// The Neo Geo core's ROM cache (package patch 0001): after a sprite or
// sample ROM failed to load the cache is built again at the next launch; if
// one fails in that build too, the file is used as it is instead of being
// rebuilt for ever. The core's own NeoLoadSprites(),
// NeoLoadADPCM() and neo_romcache.cpp, linked with stubs for the rest of
// FB Alpha, build a small cache; BurnLoadRom() fails on demand.
//   test_neocache <cache dir>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "neogeo.h"

#define SPRITE	0x20000
#define ADPCM	0x10000

UINT32 nNeoActiveSlot = 0;
UINT8* NeoSpriteROM[MAX_SLOT];
UINT8* YM2610ADPCMAROM[MAX_SLOT];
UINT8* YM2610ADPCMBROM[MAX_SLOT];

extern UINT32 nNeoCacheExtraKey;	// from the ROM zips' size and time
static INT32 nFail = -1;		// the ROM that does not load
static bool bGiveUp = false;		// a loader runs out of memory

// two sprite ROMs, then one sample ROM
INT32 BurnDrvGetRomInfo(struct BurnRomInfo* ri, UINT32 i)
{
	if (i > 2)
		return 1;
	ri->nLen = i < 2 ? SPRITE / 2 : ADPCM;
	ri->nType = 1;
	ri->nCrc = i + 1;
	return 0;
}
char* BurnDrvGetTextA(UINT32) { static char name[] = "x7test"; return name; }
UINT32 BurnDrvGetHardwareCode() { return 0; }
INT32 BurnDrvGetFlags() { return 0; }
INT32 BurnLoadRom(UINT8* pDest, INT32 i, INT32 nGap)
{
	if (i == nFail)
		return 1;
	for (UINT32 k = 0; k < (i < 2 ? SPRITE / 2 : ADPCM); k++)
		pDest[k * nGap] = 0x11 * (i + 1);
	return 0;
}

UINT8* BurnMalloc(INT32 size) { return (UINT8*)calloc(1, size); }
void _BurnFree(void* p) { free(p); }
INT32 BurnUpdateProgress(double, const TCHAR*, bool) { return 0; }
// the encrypted sets' path, not taken here
void NeoCMC42Init() { }
void NeoCMC50Init() { }
void NeoCMCDecrypt(INT32, UINT8*, UINT8*, INT32, INT32, INT32) { }

static int fails;

// one launch: what NeoCacheBegin() says, and for a build the loading
static INT32 Launch(INT32 nFailRom)
{
	INT32 nMode = NeoCacheBegin(SPRITE, SPRITE, ADPCM, 0, SPRITE >> 7, 0);

	nFail = nFailRom;
	if (nMode == NEO_CACHE_BUILD) {
		NeoLoadSprites(0, 2, NeoCacheSpriteROM(), SPRITE);
		NeoLoadADPCM(2, 1, NeoCacheADPCMAROM());
		NeoCacheCheckBuild(bGiveUp);
		NeoCacheFinish();
	}
	NeoCacheExit();
	return nMode;
}

static void check(bool ok, const char* what)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", what);
	if (!ok)
		fails++;
}

int main(int, char** argv)
{
	const char* rom[3] = { "a sprite ROM", "the other sprite ROM", "a sample ROM" };
	char what[96], path[1100];

	snprintf(szNeoCacheDir, sizeof(szNeoCacheDir), "%s", argv[1]);
	snprintf(path, sizeof(path), "%s/x7test.cache", argv[1]);
	nNeoCacheSetting = 2;
	for (INT32 i = 0; i < 3; i++) {
		remove(path);
		check(Launch(i) == NEO_CACHE_BUILD, "a first launch builds");
		snprintf(what, sizeof(what), "%s did not load: built again at the next", rom[i]);
		check(Launch(-1) == NEO_CACHE_BUILD, what);
		check(Launch(-1) == NEO_CACHE_HIT, "a build with every ROM loaded is kept");
	}

	remove(path);
	check(Launch(2) == NEO_CACHE_BUILD && Launch(2) == NEO_CACHE_BUILD,
		"a ROM that fails twice: two builds");
	check(Launch(-1) == NEO_CACHE_HIT, "... and no third: the file is used");
	nNeoCacheExtraKey++;
	check(Launch(2) == NEO_CACHE_BUILD, "other ROM files: built again");
	check(Launch(-1) == NEO_CACHE_BUILD,
		"... and one failure with them does not count the old ones");
	remove(path);		// "Delete Neo Geo cache"
	check(Launch(2) == NEO_CACHE_BUILD, "after a delete: built");
	nNeoCacheExtraKey++;
	check(Launch(2) == NEO_CACHE_BUILD, "a failure before the ROM files changed");
	check(Launch(-1) == NEO_CACHE_BUILD, "... does not count against the new ones");
	remove(path);
	bGiveUp = true;
	check(Launch(-1) == NEO_CACHE_BUILD && Launch(-1) == NEO_CACHE_BUILD &&
		Launch(-1) == NEO_CACHE_BUILD,
		"a loader out of memory never leaves a kept file");
	return fails != 0;
}

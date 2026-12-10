// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * sfx - the frontend's sound effects. There is no sound yet: sfx_play()
 * does nothing. The places a sound belongs call it already, so the sound
 * work only has to fill sfx.c in (it must never block the frame loop).
 */
#ifndef X7_SFX_H
#define X7_SFX_H

enum {
	SFX_PUNCH,	/* the R36S is punched (About's Easter egg) */
	SFX_HOP,	/* it hops (the mini-game) */
	SFX_CRASH,	/* it crashes into a stack */
	SFX_SCORE,	/* a stack passed, a bolt caught */
	SFX_COUNT
};

void sfx_play(int id);

#endif

// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * egg - About's Easter egg. A five times on "X7 Game version" brings out
 * the R36S, a face on its screen. Every A punches it: it rocks back and
 * springs forward, and its face gets sadder (smile, neutral, worried, sad,
 * crying); left alone it recovers. It speaks in bubbles; after ten punches
 * it gives in and offers its own one-button game, Charge Hop: it hops
 * through the gaps in stacks of cartridges, every hop costs battery, the
 * lightning bolts in the gaps charge it. The best score is kept in
 * x7-settings.cfg (egg_best); the game-over panel can also start a random
 * game of the library.
 */
#ifndef X7_EGG_H
#define X7_EGG_H

/* from the About page: the R36S comes out */
void egg_open(void);
/* everything it holds goes (the model, the face, the shelf): when its
 * page closes, when the Settings tab is left, before a game */
void egg_release(void);

#endif

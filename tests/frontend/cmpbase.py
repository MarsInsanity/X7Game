#!/usr/bin/env python3
"""
cmpbase - light mode must look as it did: every snapshot the phase 1 runs
made (kept in base-phase1) against the same run now, pixel for pixel, with
the header's clock text blanked (it is the real time in the old runs).

    cmpbase.py <base dir> <new dir>   (each with the PNGs, and regress/)

Prints the snapshots that differ with the box of the difference; the names
that are only on one side are listed apart. Exit 1 when a snapshot that
exists on both sides differs outside the allowed boxes.
"""
import os
import sys
from PIL import Image, ImageChops

base, new = sys.argv[1], sys.argv[2]
CLOCK = (440, 8, 598, 38)	# the status text, right aligned at 590
fails = 0
# What is meant to look different: the Display page (the cards and the
# brightness bar replace its list of "Coming soon" rows) and the System
# page (Time & date and Reset all settings are real rows with a chevron
# now), and the moves through them
ALLOWED = {"dem00-system", "dev04-system-with-dev", "nm03-display",
           "pg-display", "pg-system", "set09-open-mid2",
           "set09b-open-mid3", "set10-display", "set11-close-mid",
           "set13-b-ignored"}
# The Settings list has a seventh entry, Customization, between Display and
# Security: the snapshots that show the list (or slide it) differ in its
# rows. Home's options panel names the system in its automatic colours row
# ("Automatic colors for Super Nintendo: < Off >").
ALLOWED_LIST = {"nm02-settings", "nm04-list", "pg-back-at-about",
                "ren06-list-name", "set01-list", "set02-down-mid",
                "set03-storage", "set04-system", "set05-scroll-mid",
                "set06-about", "set07-top", "set08-open-mid",
                "set11b-close-mid2", "set11c-close-mid3", "set12-list-back",
                "set14-closed", "set15-to-games-mid", "tab04-mid-c",
                "tab05-settings", "tab07-mid-d", "tab10-wrap-settings",
                "tab10b-wrap-mid2"}
ALLOWED_PANEL = {"b04-panel", "e01-panel-home", "e02-emu-cycled",
                 "tab15-panel", "tab16-panel-after-r1"}
# The Game page's options panel starts with a new row, "Game info": the
# panel is a row taller (and the delete confirmation inside it moves).
ALLOWED_GAMEPANEL = {"d06-deleted", "e03-panel-game", "e04-emu-own"}
# The About page is opened a step later in its run (the Customization page
# is visited on the way): its up-time line reads a second more.
ALLOWED_UPTIME = {"pg-about"}
# The P2 run is 16 ms longer (one more Down and Up for the seventh entry):
# at its last snapshot the floating console is a step further along.
ALLOWED_FLOAT = {"set16-games"}
# The Search page reset the clip to the whole screen after its text
# field, so a frame that redrew only some rows drew the keys and the
# results over themselves (their text a little bolder): fixed, they are
# drawn once now.
ALLOWED_SEARCH = {"a02-search-kbd", "a03-results", "f02-space"}
# Third party licenses and Attribution name Noto Sans SC and JP, and the
# page shows their OFL texts after Roboto's (a longer page: a shorter
# scroll bar); with the files gone it says so for each
ALLOWED_LICENSES = {"abt07-licenses", "abt08-licenses-scrolled",
                    "abt09-licenses-page", "abt09b-licenses-end",
                    "abt11-attribution", "abt20-no-ofl", "abt21-no-ofl-end"}
# Material (Android 5 to 11): the scrolls and the tab slides run on
# FastOutSlowIn, so a picture taken mid-move shows another step, and a
# carousel lands at another moment (the floating is then at another
# step); a press shows a ripple for 400 ms; the focused tile, card or key
# is lifted.
ALLOWED_MATERIAL = {
    "b02-psx-page", "bdg01-badge-up", "bdg02-badge-mid", "dem02-toggle-on",
    "dem04-radio-mid", "dem08-rows", "dev01-two-taps", "hom02-wrap-mid",
    "hom03-left-wrap", "hom04-back", "hom06-wrap-mid", "hom07-right-wrap",
    "hom08-l2", "hom11-game-third", "hom12-game-no-wrap", "tab00-home-psx",
    "hom05-last", "hom09-r2", "hom10-game-first", "hom13-game-second",
    "tab01-mid-a", "tab02-mid-b", "tab06-wrap-games", "tab06a-wrap-mid1",
    "tab06b-wrap-mid2", "tab09-games-back", "tab10a-wrap-mid1",
    "tab11-game", "tab13-game-back", "tab14-home-again", "tab19-home-end",
    # the keyboard's focused key, lifted
    "b03-search-empty", "f01-open", "f03-after-b", "ren01-keyboard",
    "ren02-empty", "ren03-typed", "ren04-r1-ignored", "tab17-search",
    "tab18-search-after-r1"}


def grey_count(im, box):
    """pixels of the toast's grey (#D9D9D9 through the 565 screen)"""
    n = 0
    for r, g, b in im.crop(box).getdata():
        if abs(r - 222) <= 8 and abs(g - 219) <= 8 and abs(b - 222) <= 8:
            n += 1
    return n


def has_toast(old, new):
    """A toast is up in the snapshot: the old pill (r=10, 419..449) in the
    one before, or the new box (391..434) now. Those look different on
    purpose (the Android-style toast and its fade); the frames while a
    toast fades are also paced at 60 fps, so what floats may be a step
    further along in them."""
    return (grey_count(old, (100, 419, 540, 449)) > 300 or
            grey_count(new, (100, 391, 540, 434)) > 300)


def blank(im):
    im = im.convert("RGB").copy()
    im.paste((255, 255, 255), CLOCK)
    return im


def compare(sub):
    global fails
    bd, nd = os.path.join(base, sub), os.path.join(new, sub)
    same = diff = 0
    only_old, only_new = [], []
    for f in sorted(os.listdir(nd)):
        if not f.endswith(".png"):
            continue
        if not os.path.exists(os.path.join(bd, f)):
            only_new.append(f)
            continue
        a = blank(Image.open(os.path.join(bd, f)))
        b = blank(Image.open(os.path.join(nd, f)))
        d = ImageChops.difference(a, b).convert("L").point(
            lambda v: 255 if v else 0)
        bbox = d.getbbox()
        if bbox is None:
            same += 1
        else:
            n = sum(1 for v in d.getdata() if v)
            if f[:-4] in ALLOWED and not sub:
                print("  differs (expected, Display/System page): %s  "
                      "%d px, box %s" % (f, n, bbox))
                continue
            if f[:-4] in ALLOWED_LIST:
                print("  differs (expected, the Customization entry): "
                      "%s/%s  %d px, box %s" % (sub, f, n, bbox))
                continue
            if f[:-4] in ALLOWED_GAMEPANEL:
                print("  differs (expected, the Game info row): "
                      "%s/%s  %d px, box %s" % (sub, f, n, bbox))
                continue
            if f[:-4] in ALLOWED_PANEL:
                print("  differs (expected, the automatic colors row): "
                      "%s/%s  %d px, box %s" % (sub, f, n, bbox))
                continue
            if f[:-4] in ALLOWED_UPTIME and bbox[1] >= 280 and \
                    bbox[3] <= 320 and bbox[0] >= 560:
                print("  differs (expected, the up-time a second on): "
                      "%s/%s  %d px, box %s" % (sub, f, n, bbox))
                continue
            if f[:-4] in ALLOWED_LICENSES:
                print("  differs (expected, the Noto fonts' licences): "
                      "%s/%s  %d px, box %s" % (sub, f, n, bbox))
                continue
            if f[:-4] in ALLOWED_MATERIAL:
                print("  differs (expected, the Material curves, ripple "
                      "or lift): %s/%s  %d px, box %s" % (sub, f, n, bbox))
                continue
            if f[:-4] in ALLOWED_SEARCH:
                print("  differs (expected, Search no longer drawn over "
                      "itself): %s/%s  %d px, box %s" % (sub, f, n, bbox))
                continue
            if f[:-4] in ALLOWED_FLOAT and bbox[1] >= 140 and \
                    bbox[3] <= 350:
                print("  differs (expected, the floating a step on): "
                      "%s/%s  %d px, box %s" % (sub, f, n, bbox))
                continue
            if has_toast(a, b):
                print("  differs (expected, a toast is up): %s/%s  "
                      "%d px, box %s" % (sub, f, n, bbox))
                continue
            diff += 1
            print("  DIFFERS: %s/%s  %d px, box %s" % (sub, f, n, bbox))
    for f in sorted(os.listdir(bd)):
        if f.endswith(".png") and not os.path.exists(os.path.join(nd, f)):
            only_old.append(f)
    print("%s: %d identical, %d differ, %d only before, %d only now" %
          (sub or ".", same, diff, len(only_old), len(only_new)))
    if only_old:
        print("  only before: " + " ".join(only_old))
    if only_new:
        print("  only now: " + " ".join(only_new))
    return diff


total = compare("regress") + compare("")
sys.exit(1 if total else 0)

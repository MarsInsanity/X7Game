"""fillcheck - the Customization pages' preview fills the room the rows
leave (viewcards.c), for the checks of colors.sh and scenarios2.sh.

The test build traces the room whenever it changes:

    x7fe: viewcards room rows_end=R x=X y=Y w=W h=H bottom=B strip=S

(R: the rows' bottom, X Y W H: the preview's box, B: where the rows' area
ends and the hints begin, S: the swatches' middle, 0 when there are
none). A snapshot goes with the last room traced before it.

The box must be the free area: from the Settings pages' margins (20 px
each side), from just under the rows (12 px, or 28 with the swatches)
down to 8 px above the hints. In the snapshot the preview's own pixels
(anything that is not the page's colour) must reach each side of the box,
and nothing may be drawn beside it in the margins or between it and the
hints.
"""
import re

ROOM = re.compile(r'x7fe: viewcards room rows_end=(\d+) x=(\d+) y=(\d+) '
                  r'w=(\d+) h=(\d+) bottom=(\d+) strip=(\d+)')
SNAP = re.compile(r'x7fe: snapshot (\S+) ')


def rooms(err):
    """{snapshot name: (rows_end, x, y, w, h, bottom, strip)} of a run's
    stderr"""
    out, cur = {}, None
    for line in err.splitlines():
        m = ROOM.search(line)
        if m:
            cur = tuple(int(v) for v in m.groups())
            continue
        m = SNAP.search(line)
        if m and cur:
            out[m.group(1)] = cur
    return out


def _other(px, x, y, bg, tol):
    i = (y * 640 + x) * 3
    return (abs(px[i] - bg[0]) > tol or abs(px[i + 1] - bg[1]) > tol or
            abs(px[i + 2] - bg[2]) > tol)


def check(px, bg, room, tol=10, foot=12):
    """(ok, what): the box is the free area and the picture fills it.
    px: the snapshot's RGB bytes (640 x 480); bg: the page's colour;
    foot: how far above the box's foot the lowest pixel may be (a view
    card's name ends a little above it)"""
    rows_end, x, y, w, h, bottom, strip = room
    want_y = rows_end + (28 if strip else 12)
    where = ('rows end %d, box %d,%d %dx%d (free area %d,%d to %d,%d)'
             % (rows_end, x, y, w, h, 20, want_y, 620, bottom - 8))
    if (x, w, y, y + h) != (20, 600, want_y, bottom - 8):
        return False, 'the box is not the free area: ' + where
    top = left = 640
    bot = right = -1
    for yy in range(y, y + h):
        xs = [xx for xx in range(0, 640) if _other(px, xx, yy, bg, tol)]
        if not xs:
            continue
        top = min(top, yy)
        bot = max(bot, yy)
        left = min(left, xs[0])
        right = max(right, xs[-1])
    reach = (left <= x + 1 and right >= x + w - 2 and top <= y + 1 and
             bot >= y + h - 1 - foot)
    margins = not any(_other(px, xx, yy, bg, tol)
                      for yy in range(y, y + h)
                      for xx in list(range(0, x)) + list(range(x + w, 640)))
    below = not any(_other(px, xx, yy, bg, tol)
                    for yy in range(y + h, bottom) for xx in range(640))
    what = ('%s; drawn %d,%d to %d,%d; margins clear %s, hints clear %s'
            % (where, left, top, right, bot, margins, below))
    return reach and margins and below, what

# Sample X7 Game apps

The apps of [docs/MAKING-APPS.md](../docs/MAKING-APPS.md), ready to copy to
`X7DATA/apps/` on the console's card:

| Folder | What it is |
|---|---|
| `hello/` | the guide's five-minute app: `app.conf`, `run.sh` (a shell script on `x7ui.sh`), `icon.svg` and the `icon.x7i` that `tools/apps/mkicon.py` makes of it |
| `hello-c/` | the guide's compiled app: `main.c` on `libx7ui.a`, its `app.conf` and a `Makefile` for the SDK (build it first: the folder holds no binary) |
| `game-night/` | a complete app, not from the guide: a game library browser, a surprise picker, tonight's lineup, game notes and stats, using every `x7ui` dialog in one shell script. Needs the `storage.games` permission (read-only) |

`tests/x7ui/guide-check.sh` keeps `hello/`, `hello-c/` and the guide the same: the files
in the guide must equal these, the five-minute app is run through every
dialog with the PC build of `x7ui`, and the C app is compiled against
`libx7ui.a` and run the same way.

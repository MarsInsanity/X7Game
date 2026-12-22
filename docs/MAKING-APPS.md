# Making apps for X7 Game

An X7 Game app is a folder you copy to the console's SD card: a small text file that
describes it, and a shell script or a compiled program that runs. It gets the
console's own dialogs, keyboard and look through **x7ui**, and runs in a box that
lets it see only its own files and what the user allowed.

This guide is for app makers. The design behind it is
[APP-PLATFORM.md](APP-PLATFORM.md); the sample apps are in
[`apps-samples/`](../apps-samples/).

**Where things stand.** Almost everything below is built. The one piece still
coming is the SDK download; this guide says so where it matters.

| Piece | State |
|---|---|
| Starting an app in its box (`x7-launch --userapp`, `x7-sandbox`), the manifest check, the permission grants | built |
| The dialogs: `x7ui`, `x7ui.sh`, `libx7ui.a` | built |
| The icon tool `tools/apps/mkicon.py` | built |
| The Apps tab listing the apps on the card, and starting them | built (copy the folder to `X7DATA/apps/`, open the Apps tab, press A; or start it from the USB shell, section 10) |
| The permission prompt, Settings > Apps (info, permissions, storage, force stop, uninstall) | built (the prompt asks on the first start; Settings > Apps changes its mind afterwards) |
| The FN menu over a card app (Continue, Exit App) | built |
| The SDK for compiled apps as a download with each release | **coming** once the release job exists (today: build it with `make -C output sdk`, section 8) |

---

## 1. What an X7 Game app is

* **A folder on the card:** `X7DATA/apps/<id>/`. The folder's name is the app's id.
  The console sees the card as `/share`, so the app lives in `/share/apps/<id>`.
* **A manifest**, `app.conf`, in that folder: plain `Key=Value` lines.
* **An entry**: the program the manifest names. Either a shell script for BusyBox's
  `sh` (no bash on the console) or a compiled MIPS program.
* **Its own data folder**: `X7DATA/appdata/<id>/`, made the first time the app runs.
  It is the app's `$HOME`, and the only place it may write, unless the user gives it
  more.
* **One screen, no network, nothing in the background.** The app has the console to
  itself while it runs. When it exits, it is gone, together with everything it
  started.

The console is an R36S-class handheld: a 640x480 screen, a single 900 MHz MIPS core,
about 114 MiB of memory, and buttons. Keep apps small and simple.

---

## 2. The five-minute app

This app says hello, asks your name the first time, and remembers it. It has two
files. You can type or paste them exactly as they are.

<!-- file: hello/app.conf -->
```ini
# Hello: the five-minute X7 Game app
Id=hello
Name=Hello
Version=1.0
Author=Your Name
Description=Says hello and remembers your name.
Entry=run.sh
Permissions=display,input
Icon=icon
```

<!-- file: hello/run.sh -->
```sh
#!/bin/sh
# Hello: the five-minute X7 Game app
. /usr/share/x7game/x7ui.sh

# $HOME is this app's own folder on the card: what is written there stays
file="$HOME/name.txt"
name=$(cat "$file" 2>/dev/null)

if [ -z "$name" ]; then
	name=$(input "What is your name?") || exit 0
	[ -n "$name" ] || name="friend"
	printf '%s\n' "$name" > "$file"
fi

while :; do
	choice=$(menu "Hello, $name!" "Say hello" "Forget my name" "Quit") ||
		exit 0
	case $choice in
	0)
		msgbox "Hello" "Hello, $name! Have a nice day."
		;;
	1)
		if yesno "Forget" "Forget your name?" --default no; then
			rm -f "$file"
			toast "Forgotten"
			exit 0
		fi
		;;
	*)
		exit 0
		;;
	esac
done
```

What it shows:

* `. /usr/share/x7game/x7ui.sh` loads the dialog functions (`input`, `menu`, `msgbox`,
  `yesno`, `toast` ...). Each one shows a dialog and waits for the buttons.
* An answer (the name typed, the menu row chosen) comes out on the function's output,
  so `$( ... )` catches it. The **exit status** says what happened: 0 means confirmed,
  1 means cancelled with B. So `name=$(input ...) || exit 0` leaves when B is pressed.
* `menu` gives the row's number, from 0.
* `Permissions=display,input`: the screen and the buttons. Every app that shows a
  dialog needs both. Without either, every dialog ends at once with exit status 3,
  and the log says which permission is missing.
* `Icon=icon`: the app's tile shows `icon.x7i` (section 5), drawn by the Apps
  tab. The icon is optional: without one the tile shows the app's first letter.

**Save the files with Unix line endings (LF)**, not Windows ones (CRLF): a `run.sh`
whose first line ends in a carriage return does not start. Most editors have a
setting for this; in Notepad++ it is *Edit > EOL Conversion > Unix*. The manifest
may have CRLF.

**Make the icon** (optional, on a PC; section 5):

```sh
python3 tools/apps/mkicon.py icon.svg hello/icon.x7i
```

[`apps-samples/hello/`](../apps-samples/hello/) holds this app with an `icon.svg`
and the `icon.x7i` made from it.

**Put it on the card:** copy the `hello` folder into `X7DATA/apps/`, so that
`X7DATA/apps/hello/app.conf` exists. To run it, see section 10.

---

## 3. The manifest, `app.conf`

One `Key=Value` per line. Spaces around the key and the value are ignored. Lines
starting with `#` and lines without `=` are ignored. If a key appears twice, the last
one counts. Values are only ever read as text, never run.

**Limits:**

* the file is at most 8 KiB;
* a key is at most 32 bytes;
* one line per value;
* no control characters (tabs and a CR at the end of a line are fine);
* UTF-8.

If anything is wrong, the app does not start, and the reason is the first line of
`last-game.log` (section 10).

| Key | Needed | What it is |
|---|---|---|
| `Id` | yes | The folder's name, exactly. 1-31 characters `a-z 0-9 . _ -`, starting with a letter, no `..`, not ending in `.`. Not `retroarch` or `pcsx4all` (built-in apps). |
| `Name` | yes | The name on the tile, 1-64 bytes. |
| `Entry` | yes | The program to run, relative to the folder: `run.sh`, `bin/game`. Plain names of `A-Z a-z 0-9 . _ + -`; no `/` at the start, no `.` or `..`, no name starting with `-`; at most 120 bytes. It must be a real file, not a link. |
| `Args` | no | Up to 4 words passed to the entry, split at spaces (no quoting), each at most 256 bytes. |
| `Permissions` | no | Comma-separated: `display`, `input`, `audio`, `settings`, `storage.games`, `storage.saves`, `storage.photos`, `storage.music`, `storage.video`, `storage.books`, `storage.other` (section 7). Unknown words are left out. |
| `Root` | no | `ask` if the app would like full control of the console (section 7). Anything else means no. |
| `Version` | no | Free text, like `1.2`. |
| `Author` | no | Free text. |
| `MinVersion` | no | The oldest X7 Game the app runs on, as dotted numbers (`1.2`). On an older console the app does not start. |
| `Description` | no | Up to 400 bytes, shown on the app's page in Settings > Apps. |
| `Name.<lang>`, `Description.<lang>` | no | The same in another language: `Name.pt-BR=Olá`. Languages: `en pt-BR zh-CN ru de it fr es ja ar id tl vi th cnr uk`. `Name.<lang>` is the tile's name when the UI language matches. |
| `Icon` | no | The themed icon's name without `.x7i`: `Icon=icon` means `icon.x7i`, drawn by the Apps tab. |
| `IconColor` | no | The full-colour icon's name without `.x7c`; it wins over `Icon`. |
| `Category` | no | `Game`, `Utility`, `Media` or `Other` (coming: groups Settings > Apps). |
| `Order` | no | A number: where the tile goes among the apps (coming). |

---

## 4. The UI: x7ui

`x7ui` is a program on the console, `/usr/bin/x7ui`. It shows one dialog in the
console's own look and in the user's light or dark theme. Its own words (*Yes*,
*Cancel*, the button hints ...) are in the user's language. Your titles and texts
are shown as you wrote them.

`x7ui.sh` wraps each dialog in a shell function, so a script never deals with the
options. A compiled app calls the same dialogs through `libx7ui.a` (section 8).

### Exit codes

Every dialog, every `x7ui.sh` function and the `x7ui` program end with one of these:

| Code | Means |
|---|---|
| 0 | confirmed, chosen, done (also B on a dialog that only shows something: `msgbox`, `toast`, `image`, `text`) |
| 1 | cancelled: B, "No", a `wait` that timed out |
| 2 | not permitted (a storage folder the app was not given), or a file that cannot be read |
| 3 | cannot run: no screen or no buttons (the app lacks the `display` or `input` permission; stderr, so `last-game.log`, says which), bad options |
| 130 | stopped: the app is being closed (SIGTERM or SIGINT) |

**Careful with `if yesno ...`:** `if` treats every code but 0 as "no", including 3 (no
screen) and 130 (stopped). When that matters, look at the code:

```sh
yesno "Delete?" "The file goes for good."
case $? in
0) rm -f "$f" ;;
1) ;;                 # the user said no
*) exit 1 ;;          # no screen or buttons, or the app is being closed
esac
```

### The buttons in a dialog

* **A** confirms or chooses.
* **B** cancels or goes back (in the keyboard, B deletes a letter first).
* **D-pad up and down** move between rows.
* **D-pad left and right** move a slider, or jump a page in a list.
* **L1 and R1** jump: five rows in a list, ten steps on a slider, a page in a
  text.
* **X**, **Y**, **START** and **SELECT** are for the keyboard.

Apps get D-pad, A, B, X, Y, L1, R1, SELECT and START only (section 9).

### The functions of `x7ui.sh`

Load them with `. /usr/share/x7game/x7ui.sh`. It sets only `X7UI` (the program's path)
and names starting with `_x7`. Options of the `x7ui` command may follow the arguments,
for example `yesno "Q" "T" --default no`.

| Function | Shows | Prints | Exit |
|---|---|---|---|
| `msgbox TITLE TEXT [--ok WORD]` | a message in an Android style dialog, one button (OK, or WORD) | — | 0 |
| `yesno TITLE TEXT [--default no] [--yes WORD --no WORD]` | a question, two buttons: NO, YES | — | 0 yes, 1 no or B |
| `input TITLE [TEXT] [--placeholder P --max N --min N --password]` | the on-screen keyboard, starting with TEXT | the text | 0, 1 |
| `password TITLE [--min 4 --max 6]` | the keyboard for digits only, shown as dots | the digits | 0, 1 |
| `menu TITLE ITEM...` | a list of ITEMs | the row's number, from 0 | 0, 1 |
| `list TITLE [--cols N --select --index] < lines` | a list of the lines on stdin | the chosen line (its number with `--index`) | 0, 1 |
| `progress TITLE [--text T --max N] < values` | a progress bar fed by stdin | — | 0 at the end of stdin, 1 on B |
| `slider TITLE MIN MAX [VALUE] [--step N --text LABEL]` | a slider | the value | 0, 1 |
| `picker TITLE FOLDER [--filter '*.nes' --dir D --save]` | the files of a storage folder | the chosen file's full path | 0, 1, 2 |
| `toast TEXT [--ms N --wait]` | a short message at the bottom, over what is on the screen | — | 0 |
| `image FILE [TITLE]` | an `.x7c` or `.x7i` picture | — | 0, 2 |
| `textview FILE [TITLE]` | a text file to read, wrapped and scrolled | — | 0, 2 |
| `waitkey TEXT [KEY\|any] [--ms N]` | a line of text, until KEY is pressed | the button's name | 0, 1 |

### The `x7ui` command

`x7ui <command> [--option value]... [--] [items]`

* All text is UTF-8.
* The answer goes to stdout, followed by a newline. Messages for you go to stderr.
* The screen is put back as it was before the answer is printed.
* `x7ui --help` lists it all.
* An option x7ui does not know is named on stderr and left out, with the value after it if there is one that is not itself an option ("--"...): `--bogus --title T` keeps its title.

| Command | Options | Prints |
|---|---|---|
| `msgbox` | `--title T --text S [--ok WORD]` | — |
| `yesno` | `--title T --text S [--yes WORD --no WORD] [--default yes\|no]` | — |
| `menu` | `--title T --item S [--item S]...`, or the items after `--` | the index |
| `list` | `--title T --stdin [--cols 1\|2\|3] [--select] [--index]` | the line(s) |
| `input` | `--title T [--text S --placeholder S --min N --max N --password]` | the text |
| `password` | `--title T [--min 4 --max 6]` | the digits |
| `progress` | `--title T [--text S] [--max N]` (values on stdin) | — |
| `slider` | `--title T --min N --max N [--value N --step N --text LABEL]` | the value |
| `picker` | `--title T --area FOLDER [--filter PATTERN] [--dir PATH] [--save\|--open]` | the path |
| `toast` | `--text S [--ms N] [--wait]` | — |
| `image` | `--file F.x7c\|F.x7i [--title T]` | — |
| `text` | `--file F [--title T]`, or `--text S` | — |
| `wait` | `--text S [--key A\|any] [--ms N]` | the button's name |

### Each dialog

**msgbox** is an Android (Material) style dialog in the middle of the screen: the page
under it dimmed, a card with the title, the text wrapped to the card, and one text
button at the bottom right (at the bottom left right to left), written in capitals
in the accent colour. A or B closes it. A text too long for the card scrolls inside
it with Up and Down.

**yesno** is the same dialog with two buttons, set as Android sets them: the negative
one first, then the positive one (`NO   YES`, or the `--no`/`--yes` words). The positive
button has the focus first, or the negative one with `--default no`; the focus is a
filled pill. Left and Right move between the buttons, A presses the one with the
focus, and B is "no". (Exit codes and options are as before.)

**menu** is a page of rows with the title at the top. Up and Down move one row,
L1 and R1 five rows, Left and Right one page. A chooses, B cancels.

**list** shows one row per line read from stdin (up to 10,000 lines, 1 MiB). `--cols`
splits each line at tabs:

* `1` (the default): the line is the row;
* `2`: `title<TAB>value`, with the value shown at the right;
* `3`: `title<TAB>second line<TAB>value`, with the second line in small text under the title.

A chooses a row and prints the line as it was read, or its number with `--index`.
With `--select`, A ticks and unticks rows and START finishes. Each ticked line is
printed on its own line; nothing is printed when no row is ticked.

**input** is the on-screen keyboard under a text field.

* The D-pad moves over the keys, and A presses the focused key.
* X is Shift (once: one capital; twice: caps lock), Y is a space, B deletes.
* START or the Done key finishes.
* SELECT cancels. B also cancels when the field is empty.

The keyboard types letters, digits, space and `! @ # $ % ^ & * ( ) ' " - _ . : , ?`.
The options:

* `--text` is what the field starts with;
* `--placeholder` is the grey hint shown while it is empty;
* `--max` is the most bytes (default 255, at most 1000);
* `--min` is the fewest characters before Done works (a "Too short" line says so); more than `--max` is an error (exit 3), as it could never be done;
* `--password` shows dots.

**password** is the keyboard for digits only, shown as dots, 4 to 6 digits unless
`--min`/`--max` say otherwise.

**progress** shows the title, a line of text and a bar. It reads lines from its stdin:

* a number from 0 to `--max` (default 100) sets the bar;
* `-1` shows a moving bar with no measure;
* a line starting with `#` replaces the text line (a line is read up to 511 bytes, the
  rest is left out, never in the middle of a character; the page shows the first 3 lines
  the text wraps to);
* the end of the input ends the dialog with 0. A last line that no newline ended counts and
  is drawn.

B ends it with 1, and whatever writes into the pipe then stops. **Always pipe into
`progress` and `list`.** An app's own stdin never ends, so a `progress` reading it
would never finish.

```sh
for i in 1 2 3 4 5; do
	cp "big$i.dat" "$HOME/" || break
	echo $((i * 20))
done | progress "Copying" --text "Copying the files"
```

**slider** shows a bar with a knob and the value. Left and Right move it by `--step`
(hold to repeat), L1 and R1 by ten steps. A confirms, B cancels.

**picker** browses one storage folder. Folders come first, then the files that match
`--filter`. The filter is a pattern like `'*.nes'`, or several like `'*.nes;*.zip'`;
upper and lower case are the same. A opens a folder or chooses a file, and B goes up
a folder (at the top it cancels). Hidden files are not shown.

* `--dir` starts in a folder inside FOLDER. A `--dir` that points outside it, or a
  link out of it, ends with 2, also when that folder does not exist (`../nosuch`). A
  `--dir` that is not there but would be inside starts at the top of FOLDER. A link out
  is never followed while browsing either.
* `--save` adds a "Save here" row that asks for a file name with the keyboard. Choosing
  a file that exists asks before replacing it. `--save` needs the folder read-write.

The folders, and the permission each one needs:

| FOLDER | Path | Permission |
|---|---|---|
| `games` | `/share/roms` | `storage.games` |
| `saves` | `/share/saves` | `storage.saves` |
| `photos` | `/share/photos` | `storage.photos` |
| `screenshots` | `/share/screenshots` | `storage.photos` |
| `music` | `/share/music` | `storage.music` |
| `video` (or `videos`) | `/share/videos` | `storage.video` |
| `books` | `/share/books` | `storage.books` |
| `downloads` | `/share/downloads` | `storage.other` |
| `userscripts` | `/share/userscripts` | `storage.other` |
| `appdata` | `$HOME` | none: always the app's own |

A folder the app was not given shows "This app may not open that folder" and ends with 2.

**toast** shows a short message at the bottom of the screen, over whatever is there.
It fades in, stays for `--ms` milliseconds (default 2000) and fades out. With `--wait`
it stays until a button is pressed. It does not take the buttons from your app
otherwise.

**image** shows an `.x7c` (full colour) or an `.x7i` (drawn in the theme's accent on a
tile) picture, scaled to fit. There is no PNG or JPEG reader on the console. Convert
pictures with `mkicon.py` (section 5); it makes icon sizes, and the format holds up to
640x480. A or B closes.

**textview** (`x7ui text`) shows a text file, wrapped, up to 1 MiB. Up and Down scroll
3 lines; Left, Right, L1 and R1 scroll a page. A or B closes. A file that cannot be
read ends with 2.

**waitkey** (`x7ui wait`) shows a line of text in the middle of the screen until KEY is
pressed, then prints its name.

* KEY is one of `UP DOWN LEFT RIGHT A B X Y L1 R1 START SELECT`, or `any` for any
  button. The default is A.
* B ends it with 1 when KEY is not B.
* `--ms N` ends it with 1 after N milliseconds.

### Good to know

* Your text can be in any language. Latin, Cyrillic, and the common Chinese and
  Japanese characters have glyphs; others show as `?`.
* To show your own words in the user's language, `$X7_LANG` holds it (`en`, `pt-BR`,
  `zh-CN`, `ru`, `de`, `it`, `fr`, `es`, `ja`, `ar`, `id`, `tl`, `vi`, `th`, `cnr`, `uk`).
* In a language that reads right to left (Arabic), the
  dialogs mirror themselves: titles and rows start at the right, the slider and the
  progress bar fill from the right. A script has nothing to do for it.
* What an app prints on stdout and stderr goes to the console's `last-game.log`. Don't
  print secrets.
* When a dialog ends, the screen is put back as it was. A script that shows dialogs
  one after another just shows them; there is nothing to clean up.
* The volume / brightness pill appears over x7ui dialogs when the user changes the
  volume or the brightness. It does not appear over a screen an app draws itself.

---

## 5. Icons

An app can have two icons, both in X7 Game's own small formats:

* **The themed icon, `icon.x7i`**: one shape, drawn in the theme's accent colour on a
  rounded square. It fits the light and the dark theme by itself, like Android's
  themed icons. This is the one to make first.
* **The full-colour icon, `icon.x7c`** (optional): a picture drawn as it is. The format
  has no transparency, so make it a full square.

Sizes: square, 32, 48 or 64 px. The tile draws 64, so make 64.

`tools/apps/mkicon.py` (in the X7 Game repository, Python 3) makes them:

```sh
# from an SVG: needs nothing but Python
python3 tools/apps/mkicon.py icon.svg icon.x7i
# from a PNG, JPEG ... (needs Pillow: pip install pillow), with a colour icon too
python3 tools/apps/mkicon.py art.png icon.x7i --colour icon.x7c
# see both icons as the tile shows them, in both themes
python3 tools/apps/mkicon.py art.png icon.x7i --colour icon.x7c --preview tile.png
```

* **From a picture with transparency**, the opaque part is the shape. **Without
  transparency**, the dark part is the shape; `--invert` takes the light part instead.
* The shape is cut to its outline and fills the icon (`--no-trim` keeps the border,
  `--margin N` leaves N px free on each side).
* For the colour icon, clear parts become `--bg` (white by default).
* **From an SVG**, filled `<path>`, `<circle>`, `<ellipse>`, `<rect>` and `<polygon>`
  shapes are drawn, with their colours for `--colour`. Strokes, transforms, gradients
  and text are not: export such art as a PNG.
* A hole in the shape must be a hole in the path (`fill-rule="evenodd"`), not a white
  shape painted over it. Every filled shape counts as part of the icon.

`python3 tools/apps/x7icon.py icon.x7i` says what a file holds. The formats are:

```
icon.x7i   "X7I1", u16 width, u16 height (little-endian), width*height bytes of
           coverage, row by row from the top left: 0 = empty, 255 = full
icon.x7c   "X7C1", u16 width, u16 height, width*height little-endian u16 RGB565
```

Name them in the manifest: `Icon=icon` for `icon.x7i`, `IconColor=icon` for `icon.x7c`.
The Apps tab draws them on the app's tile (and Settings > Apps draws them in
its list); a missing or unreadable icon falls back to the app's first letter.

---

## 6. Files and storage

What the app sees while it runs:

| Path | What it is |
|---|---|
| `$HOME` = `/share/appdata/<id>` | **Yours.** Read and write; kept between runs and across updates of the app. It is also the folder the app starts in. |
| `$X7_APP_DIR` = `/share/apps/<id>` | Your app's own folder: **read-only** while it runs. |
| `$TMPDIR` = `/tmp` | 4 MiB of scratch space, gone when the app ends. |
| `/share/<folder>` | A storage folder the user gave the app (below), read-only or read-write as the user chose. |
| `/usr`, `/bin`, `/lib` ... | The console's system, read-only: BusyBox, `x7ui`, `x7ui.sh`, ALSA's `amixer` ... |

Nothing else of the card, nothing of `/boot`, and nothing of other apps is there.

**Storage folders.** Each `storage.*` permission opens one or two folders of the card,
read-only or read-write as the user chose. The box passes what was given in
`X7_APP_AREAS`, like `games:ro,saves:rw`. The names in it are the permissions' names
without `storage.`:

| Permission | `X7_APP_AREAS` name | Folders |
|---|---|---|
| `storage.games` | `games` | `/share/roms` |
| `storage.saves` | `saves` | `/share/saves` |
| `storage.photos` | `photos` | `/share/photos`, `/share/screenshots` |
| `storage.music` | `music` | `/share/music` |
| `storage.video` | `video` | `/share/videos` |
| `storage.books` | `books` | `/share/books` |
| `storage.other` | `other` | `/share/downloads`, `/share/userscripts` |

The easy way to let the user choose a file is the picker (section 4), which knows these
rules. Writing to a read-only folder fails with "Read-only file system".

**The environment** the app gets, and nothing else:

| Variable | Value |
|---|---|
| `HOME` | `/share/appdata/<id>` |
| `TMPDIR` | `/tmp` |
| `PATH` | `/usr/bin:/bin` |
| `X7_APP_ID` | the id |
| `X7_APP_DIR` | `/share/apps/<id>` |
| `X7_APP_AREAS` | the storage given, e.g. `games:ro,saves:rw` (empty when none) |
| `X7_UI` | `/usr/bin/x7ui` |
| `X7_THEME`, `X7_LANG` | the user's theme (`light` or `dark`) and language |
| `LANG` | the system's locale name, when it has one |
| `X7_DISPLAY_REQ` | the request file, with `settings` or `input` (below) |
| `X7_APP_ROOT` | `1` for an app running as root |

**The request file, `$X7_DISPLAY_REQ`.** The one way an app may ask the system for
something:

* `brightness=<10..255>` sets the screen's brightness. Needs `settings`.
* `active=1` says "the user is busy with me": the console then does not dim or go to
  sleep. Needs `input`, and counts at most once a second. Send it now and then while
  your app is in use without dialogs (a dialog's buttons are seen by the system
  anyway).

**Replace the file, don't append to it.** Write the whole file each time with `>`. The
system reads only the start of the file each time it changes, so lines added at the
end with `>>` are never seen.

```sh
printf 'brightness=%d\n' 120 > "$X7_DISPLAY_REQ"
printf 'active=1\n' > "$X7_DISPLAY_REQ"
```

Other keys are ignored. An app running as root has no `X7_DISPLAY_REQ`.

---

## 7. Permissions

An app lists what it needs in `Permissions=`. The user grants each permission (or
not), and can take it back. An app gets only what it listed **and** the user granted.

The grants themselves live in a file, `/boot/x7game/apps/<id>.perms`. You do
not write it by hand: the first time the app starts (outside child mode) a
prompt on the Apps tab asks for each permission the manifest listed -
**Allow** writes the grants and starts the app, **Cancel** writes only
`asked=1` and starts nothing. Afterwards the switches in Settings > Apps >
Permissions change them - a storage switch carries a Read only / Read and
write choice, read-only first - and turning Full control off there revokes
root at once. (Writing the file by hand still works, as section 10's USB
shell route shows.) In plain words:

| Permission | What the user is told | What the app gets |
|---|---|---|
| `display` | Draw on the screen | the screen (`/dev/fb0`). Every app with dialogs needs it: without it every x7ui dialog ends at once with exit 3, and `last-game.log` says "no screen ... the display permission". |
| `input` | Use the buttons | the buttons (D-pad, A, B, X, Y, L1, R1, SELECT, START). Every app with dialogs needs it: without it every x7ui dialog ends at once with exit 3 (nobody could answer it), and `last-game.log` says "no buttons ... the input permission". |
| `audio` | Play sound | the sound card (ALSA), its control node read-only: opening the sound needs it, but changing the volume is what `settings` is for |
| `settings` | Change brightness and volume | `brightness=` in the request file, and the sound card's volume (mixer) |
| `storage.games` | Your games | `/share/roms` |
| `storage.saves` | Saves and save states | `/share/saves` |
| `storage.photos` | Photos and screenshots | `/share/photos`, `/share/screenshots` |
| `storage.music` | Music | `/share/music` |
| `storage.video` | Videos | `/share/videos` |
| `storage.books` | Books | `/share/books` |
| `storage.other` | The rest of the card | `/share/downloads`, `/share/userscripts` (never the system's own folder) |

A storage permission is read-only unless the user picks read-write for it.

The permissions belong to the app that got them, told apart by its `Name` and
`Author` (not `Name.<lang>`). Keep both and an update keeps its permissions.
Change either and the console treats it as another app: it forgets the old
permissions, asks again, and drops "Show in child mode" if that was allowed in
Allow mode. This is not proof of who wrote an app: one that copies another's
`Id`, `Name` and `Author` gets that app's permissions.

**Granted folders are shared.** All apps run as the same user (`apps`), so a folder
given to two apps is open to both.

There is no network permission, because the console has no network. There is no
background permission either: an app runs only while it is on the screen.

### Root (full control)

`Root=ask` in the manifest asks the user for full control of the console. Think twice:
almost no app needs it. If the user grants it, the app runs as root, **outside the
box**. It can then:

* read, change or delete every file: your games, saves, music, photos;
* change the PIN, the settings and the console's own software, or make the card
  unusable.

X7 Game does not check such an app. **Only give this to an app you trust
completely.**

The grant belongs to exactly one version of the app. If its `Author`, `Entry`,
`Version` or `Args` changes, or any file in the app's folder does, the app runs boxed
again until the user grants root anew. A root app's folder may hold only plain files and
folders (no links), at most 1000 files and 32 MiB, or it never gets root. A root app sees every storage folder read-write in
`X7_APP_AREAS`.

### Child mode

When the console is in child mode:

* card apps follow the child-mode lists (Block / Allow) like the built-in apps,
  and the first-start prompt never shows there;
* a root grant never applies: the app runs in its box with its other permissions;
* `/share/saves` and `/share/screenshots`, when granted, are the child's own saves
  and screenshots, never the parent's.

---

## 8. Compiled apps

A compiled app is a MIPS program for the console, built with X7 Game's SDK. It can
draw the same dialogs through `libx7ui.a` and `x7ui.h`, and draw screens of its own on
x7ui's canvas.

### Licence: read this first

`libx7ui.a` is GPL-3.0-or-later, with no linking exception:

* **A compiled app that links `libx7ui.a` is a GPL-3.0-or-later work, and its source
  must be offered with it.** Put the source in the app's folder (the sample puts it in
  `source/`), or say where it can be had.
* **Shell apps that only run the `x7ui` program are not affected** and may use any
  licence.
* **An app binary that links `libx7ui.a` carries the embedded Roboto and Noto Sans
  glyphs, so the SIL Open Font License notice must ship with it.** The SDK has every
  text to ship, in its sysroot's `usr/share/x7ui/licenses/`
  (`~/x7game-sdk/mipsel-buildroot-linux-gnu/sysroot/usr/share/x7ui/licenses/` when
  unpacked as below): `GPL-3.0.txt`, `OFL-Roboto.txt`, `OFL-NotoSansSC.txt`,
  `OFL-NotoSansJP.txt`, `OFL-NotoSansArabic.txt` and `OFL-NotoSansThai.txt`.
  Copy all six into the app's
  folder (the sample's
  `make dist` does it).

### The SDK

The SDK is Buildroot's: a MIPS compiler with the console's libraries and headers,
`libx7ui.a` and `x7ui.h` included.

* **The download is coming:** it will be published with each release, next to the
  update file, once the release job exists.
* **Today, build it** from the X7 Game repository with the image:
  `make -C output sdk`. That makes `output/images/mipsel-buildroot-linux-gnu_sdk-buildroot.tar.gz`.

Unpack it anywhere on a Linux PC (or WSL), then run its `relocate-sdk.sh` once:

```sh
mkdir -p ~/x7game-sdk
tar xzf mipsel-buildroot-linux-gnu_sdk-buildroot.tar.gz -C ~/x7game-sdk --strip-components=1
~/x7game-sdk/relocate-sdk.sh
```

The compiler is `~/x7game-sdk/bin/mipsel-buildroot-linux-gnu-gcc`. It finds `x7ui.h`
and `libx7ui.a` by itself. Use the SDK from the same X7 Game release as the console's
image: `libx7ui.a` is the console's own code.

```sh
~/x7game-sdk/bin/mipsel-buildroot-linux-gnu-gcc -O2 -o bin/hello-c main.c -lx7ui -lm
```

### A complete small example

[`apps-samples/hello-c/`](../apps-samples/hello-c/) holds this program, its
`app.conf` (`Entry=bin/hello-c`, `Permissions=display,input`) and a `Makefile`. Its
`make dist SDK=~/x7game-sdk` puts together the folder to copy to the card, with the
binary, the source and the licence files from the SDK.

<!-- file: hello-c/main.c -->
```c
// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hello-c - a compiled X7 Game app on libx7ui: a menu, the keyboard, a
 * screen of its own, its name kept in $HOME (docs/MAKING-APPS.md).
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <x7ui.h>

/* "Exit App" in the console's menu sends SIGTERM: every dialog then ends
 * with X7UI_STOPPED and the app saves and leaves */
static void on_term(int sig)
{
	(void)sig;
	x7ui_stop();
}

/* a screen of the app's own, in the user's theme, until A or B */
static void say_hello(const char *name)
{
	static const char *const keys[] = { "A" };
	static const char *const words[] = { "CLOSE" };
	char line[128];
	int k;

	x7ui_fill(0, 0, 640, 480, x7ui_color(X7UI_C_BG));
	x7ui_round_rect(120, 150, 400, 140, 16, x7ui_color(X7UI_C_SURFACE));
	snprintf(line, sizeof(line), "Hello, %s!", name);
	x7ui_text_center(320, 206, 24, x7ui_color(X7UI_C_ACCENT), line);
	x7ui_hints(keys, words, 1);
	x7ui_present();
	do
		k = x7ui_key(-1);
	while (k != X7UI_A && k != X7UI_B && !x7ui_stopped());
}

int main(void)
{
	static const char *const items[] = { "Say hello", "Change my name",
					     "Quit" };
	const char *home = getenv("HOME");
	char path[512], name[64] = "";
	int choice = 0;
	FILE *f;

	signal(SIGTERM, on_term);
	snprintf(path, sizeof(path), "%s/name.txt", home ? home : ".");
	f = fopen(path, "r");
	if (f) {
		if (fgets(name, sizeof(name), f))
			name[strcspn(name, "\n")] = 0;
		fclose(f);
	}
	if (x7ui_open() != X7UI_OK) {
		/* why (no screen, no buttons) goes to the console's log */
		fprintf(stderr, "hello-c: %s\n", x7ui_error());
		return 1;
	}
	while (x7ui_menu("Hello from C", items, 3, &choice) == X7UI_OK &&
	       choice != 2) {
		if (choice == 1 || !name[0]) {
			if (x7ui_input("Your name", NULL, name, sizeof(name), 1,
				       40, 0) != X7UI_OK)
				continue;
			f = fopen(path, "w");
			if (f) {
				fprintf(f, "%s\n", name);
				fclose(f);
			}
		}
		if (choice == 0)
			say_hello(name);
	}
	x7ui_close();
	return 0;
}
```

### The C API in short

`x7ui.h` is the whole API. Every function returns an `X7UI_*` code, the same as the
exit codes above: `X7UI_OK`, `X7UI_CANCEL`, `X7UI_DENIED`, `X7UI_ERROR`, `X7UI_STOPPED`.

* **Session:**
  * `x7ui_open()` takes the screen and the buttons and reads the user's theme and
    language. Without a screen or without buttons (a missing `display` or `input`
    permission) it returns `X7UI_ERROR`, and `x7ui_error()` says why, for your log.
    `x7ui_close()` puts the screen back.
  * `x7ui_stop()` (safe in a signal handler) makes every dialog end with
    `X7UI_STOPPED`.
  * `x7ui_crash_restore()` is for a SIGSEGV/SIGABRT handler.
* **Dialogs:** `x7ui_msgbox`, `x7ui_yesno`, `x7ui_menu`, `x7ui_list`, `x7ui_input`
  (flags `X7UI_SECRET`, `X7UI_DIGITS`), `x7ui_pinpad`, `x7ui_slider`, `x7ui_pick` with `x7ui_area`,
  `x7ui_toast`, `x7ui_text_view`, `x7ui_image`, `x7ui_wait`. `x7ui_progress` draws
  one frame (its text in at most 3 lines); call `x7ui_progress_cancelled()` between
  frames to see whether B was pressed (a stop is not B: ask `x7ui_stopped()` too).
* **Buttons:** `x7ui_key(timeout_ms)` returns `X7UI_UP` ... `X7UI_SELECT` or -1
  (after the timeout, or within 100 ms of `x7ui_stop()`: a waiting app still gets to
  save and leave when Exit App sends SIGTERM). While it waits it keeps the volume pill
  up to date, presenting the canvas again with the pill over it when the pill changes.
  An app with a wait loop of its own calls `x7ui_pill_tick()` for the same.
  `x7ui_key_name()` and `x7ui_key_of()` convert to and from names.
* **Drawing your own screen:**
  * `x7ui_canvas()` is the 640x480 RGB565 picture, row by row.
  * `x7ui_color(X7UI_C_BG ...)` gives the theme's colours.
  * `x7ui_fill`, `x7ui_round_rect`, `x7ui_text`, `x7ui_text_center` and
    `x7ui_text_width` draw; text sizes are 12, 15, 16, 20 and 24 px.
  * `x7ui_hints` draws the button hints; `x7ui_present()` puts the canvas on the
    screen.
* **Words:** `x7ui_tr("Cancel")` gives x7ui's own words in the user's language.
  `x7ui_lang()` and `x7ui_dark()` say which language and theme are in use.
  `x7ui_rtl()` says whether that language reads right to left.

**Right-to-left languages.** x7ui's dialogs and `x7ui_hints` mirror themselves.
What you draw yourself is drawn where you say, so mirror it when `x7ui_rtl()` is 1,
as the console's own pages do:

* A box `w` wide at `x` goes to `640 - x - w`. Text that starts at `x` ends at
  `640 - x` (`640 - x - x7ui_text_width(size, s)` as its `x`). Centred things stay
  where they are.
* Left and Right keep meaning the sides of the screen. Where your layout is
  mirrored, a press still moves things toward the side pressed (Android does the
  same).
* Pictures (game art, photos, a picture of the console) are not flipped, and
  numbers stay as they are. `x7ui_text` orders and shapes text in any script by
  itself.

The `say_hello` screen above is centred, so it needs nothing.

Every name the library defines starts with `x7ui_`, so it never clashes with yours.
It is not thread-safe: call it from one thread. `X7UI_API_VERSION` says which API
the header describes (2 added `x7ui_rtl()`, 3 added `x7ui_dialog_drawn()`,
4 added `x7ui_pinpad()`; `#if X7UI_API_VERSION >= 2` keeps an app building
against an older SDK).

**What linking costs.** An app that calls one `x7ui_msgbox` is about 840 KiB bigger,
stripped, almost all of it the font glyphs. One copy per app: `libx7ui.a` is linked
statically.

### The screen, buttons and sound contract

* **Screen** (`display`): `/dev/fb0`, 640x480, 16 bits a pixel (RGB565).
  * The console has already switched off the text console; never switch it back
    (`KD_TEXT`).
  * An app that uses `libx7ui` must keep one page and not pan (`FBIOPAN_DISPLAY`) while
    it is open, or the console's FN menu cannot draw over it.
  * An app drawing on its own may use two pages and pan. The FN menu then draws at the
    page shown.
* **Buttons** (`input`): the pad's own event devices in `/dev/input`. In `input.h`
  terms:
  * `BTN_DPAD_*` is the D-pad;
  * `BTN_EAST` is A, `BTN_SOUTH` is B, `BTN_NORTH` is X, `BTN_WEST` is Y;
  * `BTN_TL`/`BTN_TR` are L1/R1;
  * `BTN_START`, `BTN_SELECT`.

  FN, volume and power never reach an app. `x7ui_key()` does all this for you.
* **Sound** (`audio`): ALSA, `libasound` is on the console. The volume belongs to the
  system.
* **Memory:** see section 9. When memory runs out, the app is the first program to be
  stopped.

---

## 9. Limits

* **Memory:** about 114 MiB for everything; the frontend stays in memory while an app
  runs. Use little, and free what you no longer need.
* **Processes:** at most 256 at a time. `/tmp` is 4 MiB, `/dev/shm` 1 MiB.
* **No network:** the console has no network hardware, and the box has no network
  either.
* **No background:** the app runs while it is on the screen. When its main program
  ends, everything it started ends too. There are no services and no timers after
  exit.
* **Controls:** **D-pad, A, B, X, Y, L1, R1, SELECT, START.** Nothing else reaches an
  app: not L2/R2, not FN (the console's menu), not volume, not power. x7ui's
  dialogs use only these buttons too.
* **The volume pill** shows over x7ui dialogs and, while the app waits in `x7ui_key()`,
  over the screen it presented with `x7ui_present()`.
* **Leaving:** FN opens the console's menu with Continue and Exit App.
  Exit App sends SIGTERM: save, and exit within a few seconds. In a shell
  script, `trap 'save; exit 0' TERM`; x7ui dialogs end with 130 by themselves.
* **Shell:** BusyBox `sh` (ash): POSIX shell only. No bash, no `[[ ]]`, no arrays, no
  `$'...'`. BusyBox's usual tools are there (`awk`, `sed`, `grep`, `find`, `tar`,
  `sha256sum` ...); check `busybox --list` over the USB shell.
* **stdin** of an app is the console's command channel, and it never ends: don't
  read it. Pipe into what needs input.

---

## 10. Testing

### On a PC

The X7 Game repository builds a PC version of `x7ui` for tests (Linux or WSL, with
`gcc`, `make` and `python3`). It does not open a window. It follows a script of
buttons and saves pictures of what it shows:

```sh
make -C br2-external/package/x7-frontend/src x7ui-host
X=br2-external/package/x7-frontend/src/x7ui-host
mkdir -p /tmp/shots
X7FE_SCRIPT="D,D,s1-menu,A" X7FE_OUT=/tmp/shots $X menu --title Main -- Play Settings Quit
# prints 2; /tmp/shots/1-menu.ppm is the menu as the console shows it
```

`X7FE_SCRIPT` is a comma-separated list of tokens:

* `U D L R A B X Y L1 R1 L2 R2 ST SE`: buttons;
* `w300`: wait 300 ms;
* `sNAME`: save the screen as `NAME.ppm` in `$X7FE_OUT`.

When the script runs out, a dialog still waiting ends with 130. `X7FE_ROOT=DIR` puts
every system path under DIR (a fake `/share`; a `DIR/dev/fb0` file of 640x960x2
bytes stands in for the screen). `X7_THEME=dark` and `X7_LANG=de` change the look and
the language.

To run a **whole app** on the PC, point `x7ui.sh` at the PC build with `X7UI`. Each
call of x7ui starts afresh and reads `X7FE_SCRIPT` from its start, so give each call
its own line of buttons with a small wrapper:

```sh
cat > /tmp/steps <<'EOF'
X,D,D,A,D,R,R,R,R,R,R,A,A,ST
A
A
D,D,A
EOF
cat > /tmp/step.sh <<EOF
#!/bin/sh
n=\$(cat /tmp/steps.n 2>/dev/null || echo 0); n=\$((n + 1)); echo \$n > /tmp/steps.n
X7FE_SCRIPT=\$(sed -n "\${n}p" /tmp/steps) exec $PWD/$X "\$@"
EOF
chmod +x /tmp/step.sh; rm -f /tmp/steps.n
sed "s#/usr/share/x7game/x7ui.sh#$PWD/br2-external/package/x7-frontend/src/x7ui.sh#" \
	apps-samples/hello/run.sh > /tmp/run-pc.sh
mkdir -p /tmp/hello-home
X7UI=/tmp/step.sh HOME=/tmp/hello-home sh /tmp/run-pc.sh; echo "exit $?"
cat /tmp/hello-home/name.txt      # Ann
```

The first line types "Ann" on the keyboard. The others say hello, close the message
and quit. `tests/x7ui/guide-check.sh` runs this guide's apps exactly so.

Check a script's syntax with `sh -n run.sh` (and `busybox sh -n run.sh` when you have
BusyBox). `shellcheck --shell=sh run.sh` catches bash-isms.

### On the console

The normal way is the **Apps tab**: copy the app's folder to `X7DATA/apps/`
on the card, open the Apps tab (it rescans when it is opened, so the tile
appears with no restart), and press A. The first time, the permission
prompt asks what the app may do (section 7); **Allow** writes the grants to
`/boot/x7game/apps/<id>.perms` and starts the app in its box. FN over the
running app shows Continue and Exit App, as section 9 says.

Starting it from the **USB shell** (the User Guide's section 10: the OTG
port, 115200 baud, a root prompt) is still the way to test without the
prompt, and the way to watch its exit codes directly:

1. Copy the app's folder to `X7DATA/apps/` on the card (from a PC, or over the shell).
2. Grant its permissions by hand, one `key=value` per line (the prompt
   would write this same file for you):

   ```sh
   mkdir -p /boot/x7game/apps
   printf 'display=1\ninput=1\n' > /boot/x7game/apps/hello.perms
   ```

   For storage, write `storage.saves=rw`, `storage.games=ro` and so on. For the
   others, `audio=1`, `settings=1`.
3. Pause the frontend, start the app, and give the frontend back the screen:

   ```sh
   kill -STOP $(pidof x7-frontend)
   x7-launch --userapp hello; echo "exit $?"
   kill -CONT $(pidof x7-frontend)
   ```

   Ctrl-C in the shell stops the app. Press a button afterwards to make the frontend
   draw again.
4. Read what happened in `/share/system/logs/last-game.log`. It holds the start, the
   permissions in effect, everything the app printed, and the reason when it could not
   start.

`x7-launch`'s exit codes:

| Code | Means |
|---|---|
| 2 | a bad id |
| 3 | the app can't be started (the log's first line says why: the manifest, `MinVersion` ...) |
| 4 | a game or an app is already running |
| 125 | the box could not be built (one line in the log names the step) |
| 126 | the entry could not be run (not a program, or a `#!` line with Windows line endings) |

Anything else is your app's own exit code.

---

## 11. Shipping

* **Zip the folder**, with the folder at the top of the zip: `hello.zip` holding
  `hello/app.conf`, `hello/run.sh`, `hello/icon.x7i`. The folder's name must be the
  `Id`.
* **The user unzips it into `X7DATA/apps/`** on the card (from a PC), so that
  `X7DATA/apps/hello/app.conf` exists. The Apps tab finds new folders there the next
  time it is opened.
* **An update** replaces the folder. The app's data in `X7DATA/appdata/<id>/` stays.
  The user's permissions stay too while `Name` and `Author` stay the same, but a
  root grant does not (section 7).
* **Uninstalling** is Settings > Apps > Uninstall on the console: the app
  folder, its permissions and its child-mode setting go. Deleting
  `X7DATA/apps/<id>/` on a PC removes only the app; the console keeps the
  permissions (they are on the boot partition) for when it comes back. The
  data in `X7DATA/appdata/<id>/` stays too, and any app with that `Id` can
  read it. The
  console's confirmation has one checkbox, "Keep <size> of app data.", unchecked by
  default - unchecked deletes the data in `X7DATA/appdata/<id>/` too; tick
  it to keep the data. To clear only the data and keep the app, use
  Storage & cache > Clear data there instead.
* **A compiled app** ships its binary, its source and the licence files (section 8).
  `make dist` in `apps-samples/hello-c/` shows how.

---

## 12. Using AI to make an X7 Game app

You can ask an AI assistant (ChatGPT, Claude, Gemini, ...) to write an app for you.
Copy the whole block below into the assistant and add what your app should do at the
end, where it says so. Then:

1. Check the answer against its own checklist.
2. Make the icon with `mkicon.py`.
3. Test the app on a PC (section 10) and on the console.

Read the script before you run it. You are the one who gives it its permissions.

<!-- ai-prompt -->
```text
You are writing an app for X7 Game, the system of a small handheld game console
(640x480 screen, one 900 MHz MIPS core, about 114 MiB of memory, no network).
Follow every rule below exactly. Output the complete app.

== What an app is ==
A folder on the SD card: /share/apps/<id>/ holding
  app.conf   the manifest (Key=Value lines)
  run.sh     the program: a POSIX shell script run by BusyBox sh (ash)
  icon.svg   the icon source (the user converts it to icon.x7i)
The folder name is the id: 1-31 characters a-z 0-9 . _ - , starting with a letter,
no "..", not ending in ".". Not "retroarch" or "pcsx4all".

== app.conf ==
One Key=Value per line, "#" starts a comment, at most 8 KiB, keys at most 32 bytes,
no control characters, one line per value. Keys:
  Id=<the folder name>                      (required)
  Name=<1-64 bytes>                         (required)
  Entry=run.sh                              (required; relative path, plain names)
  Version=1.0
  Author=<name>
  Description=<up to 400 bytes>
  Permissions=<comma-separated, from the list below>
  Icon=icon                                 (means icon.x7i)
  Args=<up to 4 words passed to the entry>  (optional)
  Name.<lang>=..., Description.<lang>=...   (lang: en pt-BR zh-CN ru de it fr es ja ar id tl vi th cnr uk)
Example:
  # Notes: a tiny notebook
  Id=notes
  Name=Notes
  Version=1.0
  Author=Ann
  Description=Writes short notes and reads them back.
  Entry=run.sh
  Permissions=display,input
  Icon=icon

== Permissions (ask only for what the app really uses) ==
  display         the screen. REQUIRED for any dialog.
  input           the buttons. REQUIRED for any dialog.
  audio           play sound (ALSA)
  settings        change brightness (and the sound card's volume)
  storage.games   /share/roms                        (read-only unless the user allows write)
  storage.saves   /share/saves
  storage.photos  /share/photos and /share/screenshots
  storage.music   /share/music
  storage.video   /share/videos
  storage.books   /share/books
  storage.other   /share/downloads and /share/userscripts
Do NOT use Root=ask. There is no network and no background permission.

== Where the app may write ==
  $HOME (= /share/appdata/<id>): the app's own data, kept between runs. Write here.
  $TMPDIR (= /tmp): 4 MiB scratch, deleted when the app ends.
  A storage folder above, only if granted read-write ($X7_APP_AREAS, e.g.
  "games:ro,saves:rw", lists what was granted).
The app's own folder ($X7_APP_DIR) is READ-ONLY. Nothing else of the card is visible.

== The UI: x7ui.sh ==
Start run.sh with:
  #!/bin/sh
  . /usr/share/x7game/x7ui.sh
Each function shows one dialog and waits for the buttons. The answer is printed on
stdout (catch it with $(...)); the exit status says what happened:
  0 ok/chosen   1 cancelled (B, "no", timeout)   2 not permitted or unreadable
  3 cannot run (no screen or no buttons: display or input permission missing)
  130 stopped (the app is being closed)
Functions (extra x7ui options may follow the arguments):
  msgbox TITLE TEXT [--ok WORD]                 a message; exit 0
  yesno TITLE TEXT [--default no] [--yes W --no W]   0 yes, 1 no
  input TITLE [TEXT] [--placeholder P --max N --min N --password]   prints the text
  password TITLE [--min 4 --max 6]              digits only; prints them
  menu TITLE ITEM...                            prints the chosen row's number, from 0
  list TITLE [--cols 1|2|3 --select --index] < lines
        one row per stdin line; cols 2: "title<TAB>value", cols 3:
        "title<TAB>second line<TAB>value"; prints the chosen line (or its number
        with --index); --select: A ticks rows, START finishes, prints each ticked line
  progress TITLE [--text T --max N] < values
        stdin lines: 0..max sets the bar, -1 = busy, "#text" changes the text line;
        end of stdin = done (exit 0); B = exit 1
  slider TITLE MIN MAX [VALUE] [--step N --text LABEL]   prints the value
  picker TITLE FOLDER [--filter '*.ext;*.ext2' --dir SUBFOLDER --save]
        prints the chosen file's full path. FOLDER is one of: games saves photos
        screenshots music video books downloads userscripts appdata ("appdata" =
        $HOME, always allowed; the others need their storage permission, see above;
        --save needs read-write). Not permitted: exit 2.
  toast TEXT [--ms N --wait]                    a short message at the bottom
  image FILE [TITLE]                            shows an .x7c/.x7i picture only (no PNG)
  textview FILE [TITLE]                         shows a text file, scrollable
  waitkey TEXT [KEY|any] [--ms N]               waits for a button; prints its name
The same dialogs exist as the command  x7ui <command> --title ... --text ...
(commands: msgbox yesno menu list input password progress slider picker toast image
text wait); use the functions.
Dialog buttons: A confirms, B cancels/goes back, D-pad moves, L1/R1 jump (five
list rows, ten slider steps, a page of text). In the keyboard: A
types the key, X Shift, Y space, B deletes (cancels when empty), START done, SELECT
cancels. The keyboard types letters, digits, space and ! @ # $ % ^ & * ( ) ' " - _ . : , ?
Exit status 3 or 130 must not be read as "no": after yesno, use
  yesno "Q" "Text"; case $? in 0) ...yes... ;; 1) ...no... ;; *) exit 1 ;; esac
ALWAYS pipe into progress and list. NEVER read the app's own stdin (it never ends).

== Controls and limits ==
The app gets only: D-pad, A, B, X, Y, L1, R1, SELECT, START. Not L2/R2, not FN (the
console's menu), not volume, not power. Screen 640x480. Memory is small: keep data
small. No network at all (no curl, wget, sockets). No background: when run.sh exits,
everything it started ends. stdout/stderr go to a log file: no secrets there.

== Rules ==
1. POSIX sh only, for BusyBox ash: no bash, no [[ ]], no arrays, no $'...', no
   "function" keyword, no <<< here-strings, no "source" (use "."), no echo -e
   (use printf). Use only BusyBox tools: awk sed grep cut tr sort head tail wc date
   find mkdir rm mv cp cat printf sleep test expr.
2. Write only to $HOME, $TMPDIR, or a storage folder granted read-write.
3. Files: write a whole file with ">" (replace), never build state by appending
   forever; to save safely write "$f.tmp" then mv "$f.tmp" "$f".
4. The request file $X7_DISPLAY_REQ (set when settings or input is granted):
   REPLACE it, never append: printf 'brightness=%d\n' 120 > "$X7_DISPLAY_REQ"
   (brightness 10..255 needs settings; "active=1" keeps the console awake, needs
   input).
5. Exit cleanly: handle B (cancel) on every dialog, end with "exit 0", and save on
   SIGTERM: trap 'save_state; exit 0' TERM. A dialog that returns 130 means stop now.
6. Quote every variable ("$name"). Never eval user text.
7. Text shown to the user may be in any language; $X7_LANG holds the user's language
   (en pt-BR zh-CN ru de it fr es ja ar id tl vi th cnr uk).

== Icon ==
Give icon.svg: viewBox="0 0 48 48", ONLY filled shapes (path, circle, ellipse, rect,
polygon) in one colour, no strokes, no transforms, no gradients, no text; holes must
be holes in a path with fill-rule="evenodd". A simple, bold symbol that reads at 32 px.
The user makes icon.x7i with:  python3 tools/apps/mkicon.py icon.svg icon.x7i

== Licence ==
A shell app that only runs x7ui may use any licence. (A compiled app linking
libx7ui.a would be GPL-3.0-or-later with its source offered and the Roboto/Noto OFL
notices shipped: do not write a compiled app unless asked.)

== What to output ==
1. The folder name (the id).
2. app.conf, complete.
3. run.sh, complete, starting with #!/bin/sh, with LF line endings.
4. icon.svg, complete.
5. One paragraph: what each permission is used for.
6. This checklist, each line answered yes/no:
   [ ] Id equals the folder name and follows the id rule
   [ ] Permissions include display,input and nothing unused
   [ ] Only POSIX sh, no bash features; only BusyBox tools
   [ ] Every dialog's B/cancel is handled; the script ends with exit 0
   [ ] Writes only to $HOME / $TMPDIR / granted read-write folders
   [ ] progress and list get their input from a pipe; stdin is never read
   [ ] The request file (if used) is replaced with ">", never appended
   [ ] No network, nothing left running in the background
   [ ] yesno results 3/130 are not taken as "no" where it matters
   [ ] icon.svg uses filled shapes only, 48x48 view box

== The app I want ==
<describe your app here>
```

# Translating the X7 frontend

For the native speakers reviewing the fifteen draft translations.  You
do not need the build tools, Python, or the repository to review: the
maintainer sends you one HTML file per language, you type your fixes
into it, and send one small file back.  The last section is for the
maintainer who merges the results.

The design and the code live in `docs/I18N.md`; this page is the
reviewer's guide.

## 1. What these strings are

The X7 Game frontend is the menu you use on the handheld: tabs
(Apps, Storage, Options, System), the Settings rows, the Game info and
reset pages, the clock, the toasts.  Every user-visible text is a
string in a table; the frontend looks the string up in the table of
the chosen language and falls back to English when there is no
translation.

* The source language is **English**; the English text is the key
  itself ("English-as-key"), so a row in the table reads
  `Device name    Geräte-Name`.
* Fifteen languages are drafted and all fifteen still need a native
  review: **pt-BR** (Portuguese, Brazil), **zh-CN** (Simplified
  Chinese), **ru** (Russian), **de** (German), **it** (Italian),
  **fr** (French), **es** (Spanish), **ja** (Japanese), **ar**
  (Arabic), **id** (Indonesian), **tl** (Tagalog), **vi**
  (Vietnamese), **th** (Thai), **cnr** (Montenegrin) and **uk**
  (Ukrainian).
* The strings were drafted with a machine pass and never seen by a
  native speaker.  Your review is what makes them shippable.

Deliberately **not** translated, in every language: button names
(`A`, `START`, `SELECT` …), the device name, game names and their
metadata, emulator and product names, file paths, configuration keys,
log lines, and the legal texts (they stay English).  You will see
them in the review page; leave them as they are.

## 2. The rules

### 2.1 Placeholders must stay exactly as they are

Some strings carry printf placeholders where the device puts
variables in: `%d` (a number), `%s` (text, e.g. a game name), `%ld`
(a long number), `%02d` (a number with two digits), `%%` (a literal
percent sign).  Rules:

* Keep every placeholder your key has — same conversions, in the same
  order, same length modifiers (`%ld` is a long, not an int).  You may
  move them around inside the sentence the way your language needs,
  but never drop one, add one, or change its type.
* `%d` stays `%d`; do not write "the number 3" or split `%02d` into
  parts.  A sentence like `"%s": the game file …` starts with a game
  name: keep the `"%s":` shape.
* Only plain conversions are accepted by the build: a stray `%`,
  `%n`, `%a`, `%m`, the `'` flag or positional arguments (`%1$s`) are
  refused.
* If a translation breaks a placeholder, the build drops it and the
  screen shows the English instead — that is why the merge refuses
  such rows instead of writing them.

### 2.2 Plurals

A few keys are plural: the value holds its forms separated by ` | `,
one per number class.  How many forms your language has, and which
numbers use which form:

| rule | languages | forms | example |
|---|---|---|---|---|
| one / other | de, it, es, tl (en too) | 2 | `1 Spiel \| %d Spiele` |
| 0 or 1 / other | fr, pt-BR | 2 | `%d jeu \| %d jeux` |
| one / few / many | ru, cnr, uk | 3 | `%d игра \| %d игры \| %d игр` |
| one form | zh-CN, ja, id, vi, th | 1 | `%d 个游戏` |
| zero / one / two / few / many / other | ar | 6 | see docs/I18N.md |

Two consequences:

* **Only where the first form serves 1 alone** (de, it, es, tl) may it
  write the number out: `1 Spiel`.  In French and Portuguese the
  first form serves 0 as well, and the Slavic "one" (Russian,
  Montenegrin, Ukrainian) serves 21, 31 …: there **every form keeps
  `%d`**.  Dropping it is refused.
* zh-CN, ja, id, vi and th have exactly one form — no ` | ` in the value.
* The English forms live in `assets/i18n/en.tsv` and are shown next
  to yours on the review page, so you can compare form for form.
* A plural key with a placeholder keeps the placeholder in **every**
  form (`%d alter Savestate gelöscht: %s freed | …` keeps both `%d`
  and `%s` in both forms).

### 2.3 Keep it short — the screen is 640 px

The handheld's screen is 640 pixels wide and the text areas are
narrower.  A translation that does not fit is wrapped, clipped or
pushes other controls away, so length matters:

* **Short labels** (tab names, Settings rows, page titles — keys of
  up to about 40 characters) are drawn at 20 px: keep them under
  **440 px**.
* **Hints** (the all-caps words under controls, like `CANCEL`): 15 px
  font, under **150 px**.
* **Long words** in body text (one unbroken run, no spaces): 15 px
  font, under **600 px** — CJK text breaks between characters, so it
  is exempt.

The review page measures every translation with the frontend's real
font and shows the width against the space it has (`317 / 440 px`),
so you can see at a glance what is too long.  Over-wide rows are
flagged `long`; they are warnings, not errors — sometimes the right
answer is a shorter word, sometimes the layout copes.

### 2.4 Characters the device can draw

* Latin, Cyrillic and Greek scripts use Roboto, baked into the
  frontend — ordinary characters are fine, Vietnamese's precomposed
  letters and Montenegrin's Ć ć Č č Ś ś Ź ź Ž ž included.  Thai uses
  Noto Sans Thai, also baked in: the letters, vowels, tone marks and
  punctuation of the block.  Ukrainian's ґ, є, і, ї are Roboto's too.
* **zh-CN** draws with Noto Sans SC: the common set is GB2312 level 1
  plus the UI characters.  **ja** draws with Noto Sans JP: JIS X 0208
  level 1 plus kana.  A character outside those tables shows as `?`
  on screen.  Prefer common characters; if a natural translation
  needs a rare one, note it — re-baking the font tables is the
  maintainer's job, and `check.py` reports missing characters.
* Thai is drawn one glyph at a time, without joining.  Two marks of one
  syllable stack: a tone mark after an upper vowel (`ที่`, `นี่`) is
  lifted above it (the table holds a raised copy of each tone; the
  frontend picks it when the previous character is an upper mark).  Every
  adjacent pair the draft uses is covered; write Thai normally and do not
  avoid two marks where the wording wants them.

### 2.5 Wording and tone

* **System terms follow Android.**  For the terms Android itself uses
  in Settings — Settings, Storage, Apps, Display, Date & time,
  Notification, and the like — use the wording Android uses in your
  language, so the menu reads like the phone the user already knows.
* **Tone:** a game console, not a legal document.  Short, direct.
  Where the English is imperative ("Reset all settings"), keep the
  imperative.  Toasts are one short sentence.  Settings rows are
  noun phrases or short labels.  Match the punctuation of the English
  key (the `:`, the quotes, the `…`) unless your language's own
  conventions say otherwise.
* **Formality and conventions** are yours to judge: German `Sie`,
  French `vous`, the right quotation marks, the date and time order
  (the clock format is one key, `%d:%02d AM` …, so zh-CN and ja put
  the mark first — 午前10:11).
* A row flagged **same as English** is not automatically wrong: some
  strings legitimately stay (product names, abbreviations).  Use your
  judgement.

## 3. The review page

The maintainer generates one page per language:

    python3 tools/i18n/review.py de                 # review/review-de.html
    python3 tools/i18n/review.py de --shots DIR     # with screenshots

Open it in any browser.  **It works offline** — everything, including
the screenshots, is inside the file; nothing is fetched, and nothing
you type leaves your browser.

What you see:

* **One row per string**, in source order.  The columns:
  * **key & where it is used** — the English text, the source files
    and lines (`options.c:237`), and the screens it appears on
    (chips like *Options panel*), so you know where the words sit.
  * **English** — the source (for non-plural keys the key *is* the
    English).
  * **current** — the draft translation.
  * **plural forms** — your forms next to the English ones, labelled
    (`de·one`, `de·other`), for the plural keys.
  * **width** — the measured pixel width against the space the string
    has, with a bar.
  * **flags** — `long` (over the width budget), placeholder or plural
    problems, `same` as English, missing.
  * **suggested fix** — an editable field, pre-filled with the current
    value.  **Type your correction here.**  Changed rows turn green
    and survive a reload (the browser's local storage).
* **Search** over keys, English, translations and flags; **filters**
  for *flagged only*, *my edits only*, *plural keys*, *too long*,
  *same as English*; a live counter of rows shown.
* **Screenshots** (when the maintainer generated them with
  `--shots`): the language's screens next to the English ones, per
  screen, so you can see the strings in place.  Screenshots exist for
  de, ja, ru and zh-CN today; the other pages say so.
* **Download my corrections** — the button that produces your file.

Practical notes for the reviewer:

* Type fixes only into rows you actually change; unchanged rows are
  not in your file.
* For a plural row, the fix field holds the whole value: all forms
  separated by ` | `, exactly as many as your language has (section
  2.2).
* Your fixes live in that browser until you download them.  Clearing
  the browser data, or switching machines, loses them — **download
  before you close the tab**.
* The page is generated from the TSVs at a moment in time; if the
  maintainer says the strings grew, ask for a fresh page.

## 4. Sending corrections back

**Download my corrections** saves a small TSV, e.g.
`corrections-de.tsv`:

    # one line per changed row:  key TAB new text
    Device name	Geräte-Name
    %d files	1 Datei | %d Dateien

Only the rows you changed, in the table's order, UTF-8.  Send it to
the maintainer (email, chat, a pull request — whatever the project
uses); no other file is needed.

## 5. Merging (maintainer)

    python3 tools/i18n/review.py --merge de corrections-de.tsv
    python3 tools/i18n/review.py --merge de corrections-de.tsv --dry-run
    python3 tools/i18n/review.py --merge de corrections-de.tsv --into /tmp/de.tsv

The merge applies the corrections to `assets/i18n/de.tsv` (or
`--into FILE`, e.g. a copy to test).  Every corrected value is
validated first — check.py's rules (placeholders, plural forms,
glyphs; widths stay warnings) and gen.py's format gate, the build's
own — and:

* good rows are applied; the file keeps its order and its comments;
  the write is atomic.
* bad rows are **refused**, listed with their reasons, and never
  written; a refused row makes the exit status 1.
* `--dry-run` validates and reports, writing nothing.

After a successful merge, run the checks the tool prints:

    python3 tools/i18n/check.py --lang de
    python3 tools/i18n/gen.py assets/i18n <build's i18n.h> --check

and, if a zh-CN or ja translation gained a character, re-bake the CJK
tables (`tools/i18n/mkfont_cjk.py`, see `docs/I18N.md` §4) before
committing.  Then regenerate the review pages for the next round and
commit the TSVs.

## 6. Quick reference

| language | id | plural rule | forms |
|---|---|---|---|
| German | de | one / other | `1 X \| %d Xs` |
| Italian | it | one / other | `1 X \| %d Xs` |
| Spanish | es | one / other | `1 X \| %d Xs` |
| Tagalog | tl | one / other | `1 X \| %d Xs` |
| French | fr | 0 or 1 / other | `%d X \| %d Xs` (both keep `%d`) |
| Portuguese (BR) | pt-BR | 0 or 1 / other | `%d X \| %d Xs` (both keep `%d`) |
| Russian | ru | one / few / many | 3 forms, all keep `%d` |
| Montenegrin | cnr | one / few / many | 3 forms, all keep `%d` |
| Ukrainian | uk | one / few / many | 3 forms, all keep `%d` |
| Simplified Chinese | zh-CN | one form | no `\|` |
| Japanese | ja | one form | no `\|` |
| Indonesian | id | one form | no `\|` |
| Vietnamese | vi | one form | no `\|` |
| Thai | th | one form | no `\|` |
| Arabic | ar | six CLDR forms | see docs/I18N.md |

Remember: placeholders stay exactly as they are, plural forms match
your language's rule, keep it short (640 px screen), system terms
follow Android, and download your corrections before closing the tab.
# Board files

X7 Game's own board files. The console maker's files used to be here. On
25 December 2026 this project's history was rewritten, and ours took their
place in every version, the old ones included.

The factory bootloader reads one of the two at power-on: `Bubbles.scr` on
consoles with 128 MB of RAM, `dtb.bin` on those with 256 MB. They tell it
where things lie in the memory. Both folders hold the same two files. X7 Game's
kernel does not use them: it brings its own board description
(`../x7game-r36sx.dts`).

Their source is in `br2-external/board/r36sx/board-files/` on the `main`
branch (GPL-2.0, after `rescue-board.dts` of NZEUS Deck by NZEUS LAB).
`SHA256SUMS` lists their hashes.
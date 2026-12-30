# R36S_V28: native boot diagnostic 1

This is the first boot test for the E3103 board marked **R36S_V28**.
It runs X7's own Linux kernel and a small program from RAM, not the stock
Linux system. It is not an update or a playable OS. Do not use it for an
R36SX, a V2.7 or an unconfirmed HL_R36S_V21.

## Make the test image on a PC

`make-v28-diag1.pyz` contains the image maker, X7 kernel, test filesystem
and an empty FAT volume. It needs Python 3, not a serial adapter. Put it
in a new folder on the PC. Use an **existing raw backup file** of the
whole stock card, not a drive, a folder of games or a compressed archive.
On Windows, in that folder:

```text
py -3 make-v28-diag1.pyz "C:\Backups\stock.img"
```

On Linux or macOS use `python3` instead of `py -3`. The program checks
the three required factory partitions by SHA-256. It does not copy games,
saves or settings. If any check fails, stop and report the message.
It will not overwrite an existing image.

The 128 MiB `x7game-r36s-v28-diag1-private.img` beside the program
**contains factory firmware. Keep it private.** The program does not
write a card. Never use the original card as a test card.

## What to record

Only after approval, use a spare card with nothing to keep. Leave the
original card out. Use a charged unit and make sure you know how to
switch it off physically first. This test has no power or battery UI.
Do not accept a format or repair prompt from the PC.

Film the first 30 seconds from power-on, including any logo or backlight
change. No buttons or serial cable are needed. Report the board marking,
last line visible and whether the `LIVE` spinner moves. A black screen
or a frozen logo is useful too. Neither tells us by itself whether the
loader refused the image or Linux couldn't show the framebuffer.

| Screen | What it tells us |
| --- | --- |
| 1 Linux running from RAM | The kernel and the built-in diagnostic started. |
| 2 SD partition 4 found | Linux sees partition 4 and reports the card read-only. |
| 3 PASS | The marker on the read-only SquashFS matched. Stop here. |
| E0 / E1 / E2 | Device list unavailable / SD unavailable / no partition 4. |
| E3 / E4 / E5 | Mount failed / marker missing / read failed or wrong marker. |
| E6 | Read-only status not confirmed. The test refuses to mount. |

## Build from source

From the repository root on Linux, use the GitHub source tarball of
`SiarheiVolkau/linux-hichip` at `8703c9b72f858454dc2600f5c231ad0adce6f11a`.
The build checks the archive hash. It needs the Linux build tools,
`mipsel-linux-gnu-` GCC and binutils, `dtc`, `mksquashfs`, `mkfs.fat`
and Python 3. Use a new output path without spaces. No root required.

```sh
b=br2-external/board/r36s-v28
python3 -B "$b/test.py"
bash "$b/build.sh" /path/to/linux.tar.gz "$HOME/v28-diag1"
```

The stock loader uses a GPT with its primary entry array at LBA 2016
and a copy at LBA 2. The image keeps the first five partition boundaries:
DTB at 1 MiB, AVP at 2, Linux at 4, rootfs at 7 and eromfs at 25.
Partition 6 starts at 26 MiB and is a fresh `user_data_ready` volume.
The backup GPT is at the end of the image, not the end of a larger card.
The diagnostic never mounts partition 6 or runs either system's updater.

The stock DTB is for the loader. Linux uses its own appended tree, only
the low 48 MiB, a 12 MHz SD limit and the firmware's display timing.
It tries the V28 display engine at `0x18808000`, not the R36SX's
`0x1883a000`. The factory AVP remains present. Loader acceptance, LCD
scanout and the actual SD controller all still need a board test.

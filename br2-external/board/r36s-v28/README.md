# R36S_V28: Audio & Battery (diagnostic 3)

For the E3103 board marked **R36S_V28** only. Not for an R36SX, V2.7
or unconfirmed HL_R36S_V21. This boots X7 Linux, checks the SD card,
then opens Audio & Battery in the X7 frontend. No serial cable needed.
It is not an update or a playable OS.

## Test on a spare card

If you have the private `.img.zip`, unzip it to get the `.img`. No
Python needed. **Keep the image private: it contains factory firmware.**
If you have the kit instead, make the image as described below.

Only after approval, flash the `.img` to an **empty spare microSD**.
Flashing erases the target. Leave the original card out. Decline any
format or repair prompt from the PC. Use a charged unit and make sure
you know how to switch it off physically first. **There is no automatic
low-battery shutdown.** Keep the test short. Ignore the menu battery icon.

1. Leave headphones and USB unplugged. Boot without holding any buttons.
   Look for `TEST 03`, then `3 PASS`. On **Audio & Battery**, wait about
   10 seconds. Take a photo or note the mV, ADC 1, ADC 5 and USB status.
   Report `No reading` or any error exactly as shown.
2. Keep the speaker away from your ear. Press **X once**. Listen for
   one short, quiet beep. Report the on-screen message and whether you
   heard a clear beep, silence, a pop or distortion. `Tone sent` only
   means the software sent samples. Volume buttons do not set the level.
   If the sound is loud or does not stop, switch off and report it.
3. If available, connect the normal charger to the charging port, not a
   PC. Note the readings after 10 seconds and again after unplugging.
   `Connected` means USB power was detected, not that the cell is charging.
   The charger can raise the measured voltage. Do not run the battery down.
4. Press **B** for the X7 menu. Use **R1** to reach Apps. **A** opens
   Audio & Battery or Gamepad Tester. In Gamepad Tester, hold START +
   SELECT for one second or wait 60 seconds without pressing anything
   to return. The three systems have display samples, not playable games.

Include the board marking and any freeze, flicker or blank screen in the
report. If boot stopped early, give the last message or logo instead.

## Boot messages

| Screen | What it tells us |
| --- | --- |
| 1 Linux running from RAM | The kernel and the built-in diagnostic started. |
| 2 SD partition 4 found | Linux sees partition 4 and reports the card read-only. |
| 3 PASS | The marker on the read-only SquashFS matched. Wait for Audio & Battery. |
| E0 / E1 / E2 | Device list unavailable / SD unavailable / no partition 4. |
| E3 / E4 / E5 | Mount failed / marker missing / read failed or wrong marker. |
| E6 | Read-only status not confirmed. The test refuses to mount. |
| E7 / E8 / E9 | Cannot mount procfs / grant button access / start graphics. |
| E10 / E11 | Cannot start menu process / menu process stopped. |

## Make the image from the kit instead

`make-v28-diag3.pyz` contains no factory partitions. Extract the kit into
a new folder on the PC. Use an **existing raw backup file** of the whole
stock card, not a drive, a folder of games or a compressed archive.
On Windows, in that folder:

```text
py -3 make-v28-diag3.pyz "C:\Backups\stock.img"
```

On Linux or macOS use `python3` instead of `py -3`. The program checks
the three required factory partitions by SHA-256. It writes a new 128 MiB
`x7game-r36s-v28-diag3-private.img` beside the program, not to a card.
It copies no games, saves or settings and won't overwrite an existing image.
If any check fails, stop and report the message.

## Build from source

From the repository root on Linux, use the GitHub source tarball of
`SiarheiVolkau/linux-hichip` at `8703c9b72f858454dc2600f5c231ad0adce6f11a`.
The build checks the archive hash. It needs the Linux build tools,
`mipsel-linux-gnu-` GCC and binutils, `zig` on PATH (tested with 0.17.1),
`dtc`, `mksquashfs`, `mkfs.fat` and Python 3. Use a new output path
without spaces. No root required.

```sh
b=br2-external/board/r36s-v28
python3 -B "$b/test.py"
for t in keypad gamepad monitor; do
    cc -O2 -Wall -Wextra -Werror -ffunction-sections -Wl,--gc-sections \
        -Ibr2-external/package/x7-frontend/src "$b/$t-test.c" -o "$t-test" -lm &&
        "./$t-test" || exit 1
done
bash "$b/build.sh" /path/to/linux.tar.gz "$HOME/v28-diag3"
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
`0x1883a000`. The factory AVP remains present. The menu runs unprivileged
from RAM, with read-only access to the assets on partition 4. The RAM
figure is what Linux has available within that limit, not installed RAM.

The V28 pad uses L07/L11. As in Test 02B, it reads L1 before the first clock,
then samples after rising edges and completes all 16 pulses. T22/T23
(L2/R2) are active low, as are L02 (FN) and L13/L12 (volume).
L14 (POWER) is not assigned.

`/proc/v28_adc` reads the existing ADC channels without configuring them.
The factory scale is 23.18 mV per count on channel 1. Channel 5 above
30 indicates USB power. Neither reading gives a charge percentage.
Linux opens the 48 kHz stereo playback device only for the X test.
L03–L05 carry the audio signals. A low on L15 indicates headphones and
blocks the test. The speaker amplifier on L19 stays off during the first
200 ms of playback; the signal starts after 320 ms of silence.

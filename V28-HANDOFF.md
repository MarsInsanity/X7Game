# R36S_V28 sandbox handoff — 31 December 2026

**Resume here:** Diagnostic 3 is built. Ask both testers for their
**Test 03** results before changing the audio or battery code. Neither
tester needs a serial cable. This is a native Linux diagnostic for the
HiChip E3103, not a playable OS, an update, or the R36SX image.

Start with the [tester instructions and error codes](br2-external/board/r36s-v28/README.md).
The board directory is self-contained apart from shared files in this
repository and the pinned Linux source. Clone the whole repository:

```sh
git clone --branch v28 https://github.com/MarsInsanity/X7Game.git
cd X7Game
git log --oneline -- br2-external/board/r36s-v28
```

The original local branch was `r36s-v28`. `v28` preserves its commits
and includes `main` through `8c7a3337` (DOSBox changes `0b754ec4` and
`4d675637`, then the PicoDrive fork). None changed the V28 build inputs.
Do not replace `main` or use the normal release workflow to build this.

## What actually worked

| Revision | Evidence from the handhelds |
| --- | --- |
| `ff85c16a` Test 01 | Both testers reached `3 PASS: read-only SD check`. One reported the LIVE spinner turning. The other supplied a photo. |
| `cbc2b008` Test 02 | Tester two reached Gamepad Tester and the X7 search screen. Incorrect button labels and inverted triggers made this unsuitable as a control reference. |
| `a6485bc7` Test 02B | Tester two confirmed every physical button matched its label. Keep this as the fallback. Analog sticks are out of scope. |
| `c4110dc5` Test 03 | PC checks only. Preserves the 02B mapping. Physical sound, voltage and USB detection are unconfirmed. |

For each tester, record the board marking, last boot message, and photos
after 10 seconds unplugged, on a normal charger, and unplugged again.
Capture mV, ADC 1, ADC 5 and USB status. Ask for the exact result after
one X press with headphones out, and whether they heard a beep, silence,
a pop or distortion. Keep the unit away from the ear. Have them check B
returns to the menu and R1 → Apps → Gamepad Tester still works.
Use a charged unit for a short test: **no automatic low-battery shutdown**.

## Rebuild in a clean Linux sandbox

Use an isolated checkout. Do not install tools, flash, partition, eject,
send software POWER events, sign, publish, or start CI without permission.
Keep reports, logs, photos and stock data private. Never send them to
free models. On the original shared WSL host, serialize heavy commands
with `flock -o "$HOME/.x7-heavy.lock"`. No device access is needed.

Use the [build prerequisites and host tests](br2-external/board/r36s-v28/README.md#build-from-source).
Use a fresh output directory outside Git on a Linux filesystem without
spaces. The following builds the kit and tests the native drivers without
factory files. The last command also needs `qemu-system-mipsel` on PATH
(tested with QEMU 8.2.2). Run with Python assertions enabled.

```sh
set -eu
b=br2-external/board/r36s-v28
rev=8703c9b72f858454dc2600f5c231ad0adce6f11a
work=$(mktemp -d)
curl -fL "https://codeload.github.com/SiarheiVolkau/linux-hichip/tar.gz/$rev" \
    -o "$work/linux.tar.gz"
JOBS=4 PYTHONDONTWRITEBYTECODE=1 bash "$b/build.sh" "$work/linux.tar.gz" "$work/d3"
bash "$b/native-io.sh" "$work/d3"
```

`build.sh` checks SHA-256 before unpacking. Stop on a mismatch; do not
relax the pin. The original archive hash is
`53922c469afdb0c7f5ba2dae3d1ce82f6606a62ee1128067be07a9522271a57d`.
The static frontend uses Zig 0.17.1, MIPS32r2 little-endian soft float.
Do not assume the factory CPU clock or FPU is safe to change.

**The Git branch alone cannot recreate a bootable card.** Preserve an
existing whole-card stock backup privately outside the sandbox. The
known backup is 15,728,640,000 bytes. On a trusted PC, copy only
`make-v28-diag3.pyz` from the build to a fresh directory and follow
the [offline maker instructions](br2-external/board/r36s-v28/README.md#make-the-image-from-the-kit-instead).
Never give it a device path. It checks three stock partition hashes,
creates a new 128 MiB image and refuses overwrite. For the private tester
package, ZIP the single `.img`, not the Python kit. Never publish it.
Use only an approved empty spare card; leave original cards untouched.

Original private image SHA-256 values identify the tested files, not
rebuild targets. GPT identifiers are generated afresh on each run.

```text
01   faefc57903191311d863e927c4017b7e750beb94a17b15cd38b4e1cd346d921f
02   a3d0d5ab9a28ea6c21ae91e7aa8df89ec46f30defbc4553eb8757c631843c531
02B  6484ce8260c1eeec738aae2cdff4c7a66970e5b1dd6f1537c34f791ae99c0d80
03   407797e565597db135428295d7d36fdd947297dcd99f0cfc5b190721037ee702
```

## Why the board has its own build

- Confirm `R36S_V28` and `hc1600a@dbE3103v20`. Do not assume V2.7,
  HL_R36S_V21, R36SX or SF3100 compatibility. The normal OS payloads
  exceed the factory Linux and rootfs slots. Do not move the boundaries
  without separately establishing what the bootloader accepts.
- `image.py` keeps the loader DTB, AVP and eromfs at 1, 2 and 25 MiB.
  Linux occupies 4–7 MiB and SquashFS 7–25 MiB. A new empty FAT32
  starts at 26 MiB. Primary GPT entries are at LBA 2016, copied at 2.
  Do not repair the apparent gap or run stock provisioning scripts.
- `pack.py` uses a plain gzip uImage loaded at `0x80000000`, entry
  `0x80000400`, clears firmware arguments and appends X7's own DTB.
  Keep the factory AVP and high memory intact. Linux uses only the low
  48 MiB. No UART setup: L12 is a volume button. POWER L14 is unassigned.
- `diagnostic.dts` and `diagnostic.patch` use the firmware display timing,
  640×480 at `0x18808000`, not the R36SX engine at `0x1883a000`.
  SD stays at 12 MHz and Linux exposes it read-only. `init.c` runs
  from RAM, checks BLKROGET and the exact p4 marker, then runs the
  frontend as UID/GID 1000. PASS does not mean a full SD root boot.
  `frontend.patch` applies only to a build copy. No real games or saves.
- `v28-keypad.h`: L07 clock, L11 open-drain latch/data. Read L1 before
  clocking, sample on rising edges, finish all 16 pulses. The earlier
  12-clock scan shifted buttons. T22/T23 are active low. Check labels
  individually, not only the 17/17 count. Expect two input devices.
- `v28-adc.c` observes the AVP's ADC without reconfiguration. Channel 1
  is VBAT, channel 5 is USB. The factory `S30battery` scale is 23.18 mV
  per count; 173 gives about 4010 mV. USB above 30 indicates power,
  not charging. Charger voltage affects VBAT. Do not infer a percentage.
  `No reading` is preferable to writing shared ADC configuration.
- `v28-audio.h` guards the native I2S driver. L15 low means headphones.
  Never read gated SND0 or displace an active firmware ring. L19 is
  open drain: release to mute, never drive high. `v28-tone.h` sends
  48 kHz stereo, 320 ms silence, a faded 320 ms 750 Hz tone, then
  silence. Unmute only after 200 ms of DMA progress. `Tone sent` is
  not proof of audible output. Do not bypass a busy or jack warning.

## Test coverage and limits

Host checks cover the image maker, all 65,536 serializer patterns,
gamepad events, voltage conversion, tone samples and error handling.
`native-io.sh` uses a **test-only** init and a copy of the kernel with
memory-backed registers. It exercises busy firmware, jack insertion,
stalled DMA, mute and ADC states. Its `io-test.*` directory contains
test artifacts, never a flashable image. Timing depends on host load.

Earlier local checks also verified both GPTs, payloads, Windows kit
reconstruction, and boot to `/init` under QEMU. A separate Malta fixture
exercised virtual SD, marker errors E3–E5, the menu and all 17 buttons.
Its extra keyboard explains three devices. Those machine-specific
fixtures are not part of the build. QEMU does not reproduce the physical
HiChip display, SD controller, DAC, battery circuitry or factory AVP.

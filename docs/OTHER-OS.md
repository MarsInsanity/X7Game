# Run another operating system from X7 Game

This is for people who write their own firmware for these consoles and want
their kernel to start on them, including the V2.7 and V3.0 consoles whose
bootloader only starts an encrypted kernel. X7 Game's kernel is one the
bootloader accepts, so X7 Game can be the launcher: at power-on it loads your
kernel with `kexec` and jumps into it. X7 Game never comes up.

**Status: untested on hardware.** Everything here is written from the
source code of X7 Game, of the Linux kernel it builds, and of kexec-tools.
No kernel has been started this way on hardware so far, and the kernel change
that hands your kernel its device tree (patch `0021`) is as new as the rest.
The places where this document guesses or could not check are marked
**(unverified)**, and section 5 lists the things a first test should look at.

Contents: 1 What it does, 2 Quick start, 3 Building a kernel for this console,
4 Trying it by hand first, 5 The machine at hand-over, 6 Your root file
system, 7 Going back to X7 Game, 8 Troubleshooting, 9 Licences.

## 1. What it does

Linux can start another kernel from the running one without the bootloader:
`kexec`. X7 Game's kernel is built with it (`CONFIG_KEXEC=y`) and the image
carries kexec-tools (`/usr/sbin/kexec`).

At power-on, X7 Game's start script `S07x7kexec` looks in the data partition
(X7DATA, the big drive a PC shows) for a folder `os/`. If `os/kernel` is
there, the script loads it with `kexec -l`, closes X7DATA and X7GAME cleanly
and runs `kexec -e`. If anything is wrong, or you hold **B** while switching
on, X7 Game starts as usual and the log tells you why.

It runs after `S06x7update` (a waiting X7 Game update still installs first)
and before the USB, sound, screen and memory scripts, so as little of the
console as possible is in use when your kernel takes over.

The same boot, in order: bootloader (NOR flash) → X7 Game's kernel →
`S00x7boot` (mount X7GAME at `/boot`) → `S01x7power` (battery check) →
`S05x7data` (mount X7DATA at `/share`) → `S06x7update` → **`S07x7kexec`** →
your kernel.

There is no special handling for child mode or a Security PIN: whoever has
the card can change `os/` on a PC anyway.

## 2. Quick start

1. Make an `os` folder at the top of **X7DATA** (the big drive; not the small
   X7GAME drive) and put these in it. **Nothing else in `os/` is read** by
   X7 Game, so your own files may live there too.

   | File | Needed | What |
   |---|---|---|
   | `kernel` | yes | Your kernel as an **ELF `vmlinux`**. A plain file, 1 byte to 24 MiB, and the kernel refuses an image of more than **half of the RAM** it has at that point (about 20 MiB, see section 5). |
   | `board.dtb` | no | A compiled device tree (it must start with the magic `d0 0d fe ed`), up to 1 MiB. Passed as `--dtb=`, and handed to your kernel **as it is**. Without it, kexec-tools builds one from X7 Game's own running tree. |
   | `cmdline.txt` | no | Its **first line** is the kernel command line: printable ASCII only, at most **500 bytes** (**470** when there is no `board.dtb`). A UTF-8 byte order mark at the start is ignored. Without the file and without a `board.dtb`, X7 Game's own command line is reused (`--reuse-cmdline`). Without the file but **with** a `board.dtb`, no command line is passed at all: the tree's own `/chosen/bootargs` is it. |

   A link, a folder or a pipe in the place of a file is refused (nothing is
   followed). An empty file, or one over its limit, is refused too. A
   `cmdline.txt` with a control character (a tab, an escape, a stray byte),
   an empty first line or a first line over its limit is refused. Windows line
   ends (CR LF) are fine; lines after the first are ignored. (Why 500 and 470:
   see section 3.)

   **`cmdline.txt` and `board.dtb` together:** kexec-tools does not write the
   command line into a tree you give it. Then your kernel reads its command
   line from the `/chosen/bootargs` of your `board.dtb`, and `cmdline.txt` has
   no effect (the log says so). Use `cmdline.txt` without `board.dtb`, or put
   the command line in the tree.
2. Eject the card, put it in the console, switch it on.
3. **To start X7 Game instead, hold B** while switching on, and keep holding it
   until X7 Game's own screen appears. The check is made a few seconds into
   the boot. (Whether the bootloader itself reacts to B is **unverified**.)
4. The log is on the small drive, **X7GAME**, in `x7game/logs/kexec.log` (the
   one before it is `kexec-previous.log`). It is written at every start that
   finds `os/kernel`, and is the first thing to read when it does not work.

While the other kernel loads, the screen shows X7 Game's start page, with
"Starting the other OS..." as its last line (only with Boot/shutdown console
text off, the default). When X7 Game refuses a file or kexec fails, a short
message is printed ("The other OS could not be started. See logs/kexec.log on
X7GAME.") and X7 Game starts as usual; `/run/x7-kexec.state` holds one word
for scripts: `bad-files`, `load-failed`, `skipped-b`, `data-dirty` (X7DATA was
not closed cleanly: X7 Game starts so that its repair prompt can run first) or
`exec-failed` (the last hand-over came back from `kexec -e`: skipped once, see
section 7).

## 3. Building a kernel for this console

### The hardware and where X7 Game's kernel comes from

- SoC: **HiChip E3100** (HC16xx family), board HC16E3100V20. One MIPS 74Kc
  core, MIPS32r2, little endian, with an FPU. 256 MB DDR3, of which only the
  lower 128 MiB is real (section 5). `docs/HARDWARE.md` has what is known of
  the hardware and where each fact comes from.
- The factory CPU clock of 1188 MHz corrupts FPU stores, so X7 Game's kernel
  runs at 900 MHz (kernel option `nzclk=900`, patch 0002/0012).
- Kernel source: Siarhei Volkau's
  [linux-hichip](https://github.com/SiarheiVolkau/linux-hichip) (`hc16xx-7.2`),
  in X7 Game's fork
  [MarsInsanity/linux-hichip](https://github.com/MarsInsanity/linux-hichip) at
  the tag **`x7game-base-da5f1a22`** (commit
  `da5f1a22ef2ff5c46aa3f750fa10825813970b09`). The drivers for this console
  (buttons, framebuffer, sound, battery, the AVP memory) come from
  [NZEUS Deck](https://github.com/nzeuslab/nzeus-deck) by NZEUS LAB, who
  measured them on real consoles.
- X7 Game adds 34 patches to it: `br2-external/board/r36sx/patches/linux/`
  (`0001`…`0023`: timer, `nzclk`, the GMA framebuffer, the battery/power
  driver, the AVP RAM release, MUSB, sound, headphones, page flipping and
  scaling, and `UHI_BOOT` so that kexec hands over the device tree;
  `0024`…`0033`: a faster start. Above all the SD card, which the kernel
  takes over as the bootloader left it when the device tree says
  `x7,sd-running`, the AVP's memory, which comes without the long check
  when the AVP has X7 Game's stand-in, and exFAT, which finds a name in a
  large folder in a fifth of the time; `0034`: a fault of Linux's exFAT, whose
  look for a name could leave a folder that was filled exactly to its end).
  Its configuration is `linux.config`
  (NZEUS Deck's public config) plus `linux-x7.fragment`, both in
  `br2-external/board/r36sx/`. The build is Buildroot (`scripts/build.sh`);
  the kernel ELF it leaves is `output/images/vmlinux`.
- The board description (device tree) your kernel needs is
  `br2-external/board/r36sx/x7game-r36sx.dts`. Start from it. Its
  `bootargs = "@BOOTARGS@"` is filled in by `mkx7boot.py` at build time, and
  `dtc` compiles it.

### What kexec-tools accepts

The facts below are read from kexec-tools' MIPS code
(`kexec/arch/mips/` in the
[kexec-tools source](https://git.kernel.org/pub/scm/utils/kernel/kexec/kexec-tools.git),
read in the GitHub mirror `horms/kexec-tools`, branch `master`). They were
**not** checked against the exact release Buildroot builds into the image
(**unverified**); `kexec --version` on the console says which it is.

- **Only ELF.** The MIPS loader knows one file type, `elf-mips`: a 32-bit
  executable ELF for `EM_MIPS` (`ET_EXEC`). A `uImage`, a `vmlinux.bin`, a
  raw binary or a `zImage` is not accepted ("Cannot determine the file type").
  Use the plain **`vmlinux`**.
- **No relocation.** Each `PT_LOAD` segment goes where the ELF says. The
  address is the segment's physical address with the top bit cleared
  (`0x80100000` → `0x00100000`), and the entry point is `e_entry` the same
  way. X7 Game's own kernel loads at `0x80100000` too. Segments must lie in
  RAM the running kernel lists as `System RAM` (`cat /proc/iomem` on the
  console) and not on top of the reserved boot picture
  (`0x02f92000`–`0x030bf000`). Loading over the address the running kernel
  sits at is fine: the copy is done at `kexec -e`, at the last moment.
- **No shim.** X7 Game's own boot image has a small shim behind the kernel for
  the bootloader. kexec jumps straight to your kernel's `e_entry`
  (`kernel_entry`), in the kernel's own segment (KSEG0), MMU on, caches as the
  running kernel left them.
- **Options X7 Game's script uses:** `--dtb=FILE`, `--command-line=STRING`
  or `--reuse-cmdline`. kexec-tools' MIPS loader also knows `--append` (the
  same as `--command-line`) and `--initrd=FILE`; the script does not pass
  those, so build your initramfs into the kernel.
- **The command line** is copied into a **512-byte buffer** after the text
  `kexec ` in kexec-tools, with no length check. That is why `cmdline.txt` is
  limited to 500 bytes. Without `--dtb`, the tree builder (`fs2dt.c`) holds
  the line in another 512-byte buffer and may add to it (next bullet), so the
  limit is **470 bytes** then, and a running command line (`--reuse-cmdline`,
  used only with no `board.dtb` and no `cmdline.txt`) over 470 bytes is not
  reused either. With `--reuse-cmdline`, kexec-tools reads `/proc/cmdline` and
  drops `BOOT_IMAGE=`. With a `board.dtb` and no `cmdline.txt` no command-line
  option is passed, and there is no length check.
- **The device tree, with `--dtb=`.** kexec-tools reads your file and loads it
  **as it is**. It does **not** put the command line into it: the command line
  then goes only to a legacy buffer (`kexec <command line>`) that nothing
  points to. Your tree's own `/chosen/bootargs` is what your kernel gets.
- **The device tree, without `--dtb`.** kexec-tools builds one, in
  `create_flatten_tree()`, from **`/proc/device-tree/`**, the live tree of the
  running kernel (X7 Game's own), and sets `/chosen/bootargs` to the command
  line. It prints `Modified cmdline:` with the result (it is in the log). Two
  details: when the new command line has **no `root=`**, kexec-tools **appends
  the old one** (`root=/dev/mmcblk0p2` from X7 Game's own `bootargs`), so put
  your own `root=` in `cmdline.txt` if it matters; and it does **not** read
  `/sys/firmware/fdt` (the raw copy of the tree X7 Game's kernel was started
  with). X7 Game's kernel has `/proc/device-tree` (`CONFIG_PROC_FS`,
  `CONFIG_OF`, `CONFIG_OF_KOBJ`, `CONFIG_SYSFS`) and also `/sys/firmware/fdt`
  (`OF_EARLY_FLATTREE` and sysfs): `cat /sys/firmware/fdt > x7.dtb` on the
  console gives you X7 Game's tree as a starting point (decompile it with
  `dtc -I dtb -O dts`; the source is in the repository).
- **No crash dump.** `kexec -p` and kdump are not supported here:
  `CONFIG_CRASH_DUMP` is off in X7 Game's kernel (it would move the kernel's
  load address to `0x84000000`; the bootloader loads it at `0x80100000`).
  Only plain `kexec -l` and `kexec -e` are used.

### What your kernel receives

When the running kernel jumps, it sets the new kernel's four boot registers
from `kexec_args`. In the Linux source X7 Game builds
(`arch/mips/kernel/machine_kexec.c`) that happens only with
`CONFIG_UHI_BOOT`. X7 Game's kernel now selects it for the HiChip machine type
(kernel patch `0021-MIPS-hichip-select-UHI_BOOT-so-kexec-passes-the-device-tree`),
so your kernel starts with the **UHI** convention:

| Register | Value |
|---|---|
| `a0` | `-2` (`0xfffffffe`) |
| `a1` | the address of the device tree, a KSEG0 address. kexec-tools puts the tree at the **top of System RAM** (it asks for the highest free place), which is **inside the AVP area** that section 5 calls unproven |
| `a2`, `a3` | 0 |

The tree is your `board.dtb`, or the one kexec-tools built (see above). The
CPU is in the state described in section 5. (Without patch 0021, which is how
a build from before it behaves, `a0` to `a3` are all 0 and no tree arrives.)

If your kernel is a Linux for this console built like X7 Game's (MIPS generic
platform, `arch/mips/include/asm/bootinfo.h`), its `get_fdt()` takes the tree
in this order:

1. **A valid tree appended to the kernel**
   (`CONFIG_MIPS_RAW_APPENDED_DTB` or `CONFIG_MIPS_ELF_APPENDED_DTB`, with a
   good `d00dfeed` header at `__appended_dtb`). If there is one, **it wins and
   the tree kexec passed is ignored**, `board.dtb` and `cmdline.txt` with it.
2. **`a0 == -2`**: the tree at `a1`. This is the kexec case.
3. `CONFIG_BUILTIN_DTB`: a tree built into the kernel.

A kernel exported as an ELF has no tree glued to its end, so (1) finds nothing
in the usual case. With `CONFIG_MIPS_RAW_APPENDED_DTB` the area after the image
is 1 MiB the linker leaves empty; the kernel zeroes every destination page
before it copies a segment into it (`kimage_load_normal_segment`), so no stale
tree from the old kernel can be found there. For a kernel that is not Linux,
or not this platform code, read `a0` and `a1` as above. The command line is in the tree's `/chosen/bootargs`; X7
Game's kernel uses `CONFIG_MIPS_CMDLINE_DTB_EXTEND` (the tree's command line,
then any built-in one).

**Using X7 Game's own kernel as a test kernel.** Its ELF `vmlinux` should
boot this way: it has `CONFIG_UHI_BOOT` and `CONFIG_MIPS_RAW_APPENDED_DTB`,
the tree is not in the ELF, so (1) finds no header and (2) takes the tree
kexec built from the running one. **(unverified: nobody has run it)** Where to
get it: the CI build artifact (`x7game-dev-<commit>` from a run of the "Build
X7 Game" workflow) has it as `kexec-test/vmlinux.xz`; unpack it with `xz -d`.
Releases do not carry it, and the kernel inside the image is a compressed raw
`uImage`, which kexec cannot load. Or build it yourself (`scripts/build.sh`, see
the README) and take `output/images/vmlinux`. Use the `vmlinux` from the same
build as the image on the card. On a PC copy it to the top of the
X7DATA drive as `vmlinux-selftest`, put the card in the console and, from the
USB shell:

```
kexec -d -l /share/vmlinux-selftest --reuse-cmdline
cat /sys/kernel/kexec_loaded                # 1
```

and the steps of section 4. If it works, the console restarts into X7 Game's
kernel and the game list comes back. **Do not use this file as
`os/kernel`:** it would start X7 Game's kernel, whose `S07x7kexec` finds
`os/kernel` again, and so on without end (until you hold B).

For orientation, X7 Game's own kernel starts with this command line (slot A):

```
console=tty0 root=/dev/mmcblk0p2 rootfstype=squashfs ro rootwait
blkdevparts=mmcblk0:48M@1M(x7boot),487M(x7rootA),488M(x7rootB),-(x7data)
panic=0 clk_ignore_unused nzclk=900 consoleblank=0 loglevel=3
vt.global_cursor_default=0 sysctl.vm.compaction_proactiveness=0
```

(one line; from `post-image.sh`). `nzclk=900` and `clk_ignore_unused` come from
X7 Game's patches and the driver set of the fork.

## 4. Trying it by hand first

You do not have to reboot for every attempt. With the USB shell
(README, "USB shell": switch it on under Settings › System › Developer options
› USB debug shell, then open the COM port at 115200 baud) you are root on the
console. Everything below needs root: `kexec` uses `CAP_SYS_BOOT`, and the
apps the console runs as `apps` cannot use it.

Copy your kernel somewhere you can read it (`/share` is X7DATA), then:

```
kexec -d -l /share/os/kernel --reuse-cmdline
```

`-d` prints what kexec-tools does. Errors show here instead of in a log. Then
look at `cat /sys/kernel/kexec_loaded` (1 = loaded). To start it:

```
sync
/etc/init.d/S05x7data stop        # X7DATA: umount, or read-only if busy
/usr/libexec/x7-clock save
sync
umount /boot                      # X7GAME
kexec -e
```

These are the same steps `S07x7kexec` runs, in the same order. From the shell
they may fail with "busy", because X7 Game's frontend, `x7-hwmon` and the
shell are running and init restarts them if you stop them. Then use
`mount -o remount,ro /boot` and `mount -o remount,ro /share` (or skip them
and accept that X7DATA is offered a repair after the next X7 Game start).
`S07x7kexec` itself does not have this problem: no daemon is running at that
point of the boot. For quick turns the simplest way is: copy the kernel to
`X7DATA/os/`, eject, boot, read `kexec.log`.

`kexec -e` also takes network interfaces down (kexec-tools' default); none are
up before the USB gadget starts.

## 5. The machine at hand-over

### Memory

- 256 MB of DDR3 are fitted, but **the upper 128 MiB mirror the lower 128 MiB**
  (NZEUS measured it). Use the lower half only: `0`–`0x08000000`.
- X7 Game's device tree declares RAM at `0x00000000`–`0x02f91e50` and
  `0x030bf000`–`0x08000000`, about **117 MiB** with everything released.
- **`0x02f92000`–`0x030bf000` is the bootloader's boot framebuffer and
  logo.** Keep out of it unless you have finished with the picture.
- `0x030bf000`–`0x08000000` (about 79 MiB) is the area HiChip's AVP firmware
  would use. X7 Game reserves it at boot and gives it to Linux only when
  `S40x7ram` asks for it and a check has shown that nothing writes it: a short
  one with X7 Game's stand-in on the AVP, else one of 10 seconds. **That check
  has not run yet when `S07x7kexec` runs**, so X7 Game has not proven this
  memory free in this boot. NZEUS measured that the stand-in leaves it alone,
  so your kernel can use it, but treat it as unproven until a test says
  otherwise **(unverified here)**. This matters for the device tree too:
  kexec-tools puts it at the top of System RAM, which is inside this area.
- The bootloader keeps a heap from `0x01da0000`. X7 Game's kernel is linked
  below it. After the bootloader has handed over, nothing uses it any more
  **(unverified)**.
- **Size limit: half of MemTotal.** The kernel refuses (`kexec_load failed:
  Invalid argument`) an image whose segments, counted by their **memory size**
  (the BSS and any built-in initramfs included, not only the file's size), add
  up to more than half of `totalram_pages()`. At `S07x7kexec` time the AVP
  area is still reserved (`S40x7ram` frees it later), so `MemTotal` is only
  about 40 MiB and the ceiling is **about 20 MiB**. The script logs `MemTotal`
  and the half before it runs `kexec -l`. Its own limit on the `kernel` file
  is 24 MiB: `kexec -l` also holds the file whole in RAM next to the kernel's
  copy, so a bigger file cannot be loaded whatever it holds. Strip your
  `vmlinux` (`strip`, no debug info).

### The AVP co-processor

The console has a second CPU, the **AVP**, that runs HiChip's RTOS on the
stock system and does the display, sound and backlight there. **HiChip's
firmware is not running.** X7 Game puts a 5-instruction stand-in in its place
(`avp.uImage`, made by `mkx7boot.py`), and the Linux drivers run the
hardware directly. Your kernel must do the same, or use X7 Game's drivers
(the `0003`…`0020` patches).

### What has run before the hand-over

- **The kernel**, with every built-in driver probed: the GMA framebuffer (it
  has taken the screen over from the boot logo, and the framebuffer console is
  on tty1), the button devices (the 12-bit shift register, polled every 16 ms,
  and the gpio keys), the battery/power driver, the sound card (the amp is
  off until a stream starts), the MUSB USB controller (no gadget set up yet),
  the SD card controller, the backlight `r36s-pwm`, the AVP RAM driver
  (waiting). CPU clock set to 900 MHz.
- **Start scripts:** `S00x7boot` (X7GAME mounted, settings read, the clock put
  back), `S01x7power` (the battery check), `S05x7data` (X7DATA mounted, and
  formatted on a brand-new card), `S06x7update` (no update waiting).
- **Not yet started:** screen options such as write-combining and hardware
  scaling (`S32x7display`, the last script before the menu), and the second
  half of the start, which runs beside the menu (`rcL`): sound settings
  (`S30x7audio`), X7DATA's missing folders (`S10x7folders`), the USB
  serial/network gadget (`S20x7usb`), the AVP memory release (`S40x7ram`),
  zram swap (`S41x7zram`), `S90x7games` (power-off only) and `S99x7done` (the
  boot report). The daemons that init starts **after** the first half are not running either:
  `x7-hwmon` (so no power-button handling, no idle off, no volume keys),
  `x7-padd`, the frontend, `x7-remoted`, and the USB shell.
- **Unmounted cleanly:** X7DATA (`/dev/mmcblk0p4` in X7 Game's kernel, the
  second entry of the card's partition table) and X7GAME (`/dev/mmcblk0p1`).
  The kernel's `kexec` path then calls the drivers' `shutdown` hooks
  (`kernel_restart_prepare`); whether each of this console's drivers has one
  is **unverified**.
- The display controller **keeps scanning out** of the buffer X7 Game's
  framebuffer driver gave it (a layer descriptor in RAM, `GMA_DMBA`
  `0x1883a304`, see `docs/HARDWARE.md`). That buffer is in the old kernel's
  memory, which your kernel will overwrite. The screen shows noise until your
  driver points the layer at its own buffer **(unverified)**; do that early.
- The CPU clock is left at 900 MHz in the hardware. Whether your kernel keeps
  it there or changes it is up to your kernel's clock code **(unverified)**.

### What a first test should look at

1. Is anything on the screen after the "Starting the other OS..." line, even
   noise? If not, the kernel probably never ran: is the entry point in RAM?
2. Does the kernel see its device tree, command line and console? Section 3
   says what arrives (`a0 = -2`, `a1` = the tree) and when a tree appended to
   your kernel hides it. The self-test kernel of section 3 checks the path
   without your own code in it.
3. Are the buttons, the display and the SD card found by your drivers? They
   are the same hardware X7 Game's kernel drives.

## 6. Your root file system

Your kernel needs a root. The choices, safest first:

1. **An initramfs inside the kernel** (`CONFIG_INITRAMFS_SOURCE`). It needs no
   storage and cannot damage the card. X7 Game's own kernel has no initramfs
   (`CONFIG_BLK_DEV_INITRD` is off), so yours needs it turned on. **Mind the
   size limit of section 5:** the initramfs is part of the kernel image, and
   the kernel refuses an image of more than half of the RAM it has at hand-over
   (about 20 MiB of memory size, BSS included). A bigger root belongs on
   X7DATA (choice 2), mounted after your kernel has the whole 117 MiB.
2. **Files in X7DATA** (the exFAT or FAT32 partition): your kernel needs the
   `exfat` or `vfat` driver, mounts the partition from an initramfs and
   loop-mounts an image file (ext4, squashfs). X7DATA is the partition a PC
   sees as the big drive.
3. **A card of your own.** Develop with a spare card: flash X7 Game's image on
   it (it must boot to run `S07x7kexec`), then keep your OS on the card's
   free parts as you like. An X7 Game update or a re-flash of the card
   overwrites everything before X7DATA.
4. **Partitions on X7 Game's card.** Be careful here. Do not change the first
   1 GiB.

What X7 Game's card looks like (from `post-image.sh`, layout 2):

| Where | What | Linux name in X7 Game's kernel |
|---|---|---|
| 0–1 MiB | partition table (MBR) | |
| 1–49 MiB | partition 1: FAT32 **X7GAME**: the bootloader files in `cubegm/`, settings, logs | `mmcblk0p1` |
| 49–536 MiB | system slot A (squashfs), **not in the partition table** | `mmcblk0p2` |
| 536–1024 MiB | system slot B (squashfs), **not in the partition table** | `mmcblk0p3` |
| 1024 MiB – end | partition 2 in the table: **X7DATA** (exFAT), made at the first start | `mmcblk0p4` |

The slots are hidden from PCs: X7 Game's kernel finds them through the
`blkdevparts=` text on its command line. Without that text (your kernel, or a
`cmdline.txt` that leaves it out) you see two partitions: `mmcblk0p1` and
`mmcblk0p2` (X7DATA). Do not write the slots: A holds the running X7 Game,
and an update writes B and the boot files in X7GAME. X7DATA must keep its
start at 1 GiB, and X7 Game never formats a partition that holds a file
system. Do not shrink X7DATA to make room unless you also keep its entry
true to its size: `S05x7data` repairs an entry that is shorter than its file
system.

Your kernel must keep to the one rule that matters most: do not mount X7DATA
read-write and then switch the power off without unmounting it. X7 Game takes
that as "not closed cleanly" and offers to check it at the next start.

## 7. Going back to X7 Game

- **Hold B at power-on** (and keep holding it until X7 Game appears). The log
  says "B is held".
- Or **take `os/kernel` away on a PC** (rename the folder `os` or delete the
  file). X7 Game then starts as usual, with no state and no log.
- To go back from a running kernel of your own, switch the console off and on
  as the console always does: power off with the POWER button, if your
  kernel handles it, or hold POWER for about 7 seconds (the hardware cuts the
  power then).
- **A kernel that hangs does not restart the console.** Once `kexec -e` has
  jumped, nothing of X7 Game is left to notice: hold POWER for about 7 seconds
  to switch it off.
- **A restart loop** has two causes: `kexec -e` returned (see below), or the
  new kernel started and panicked (a `panic=` timeout on its command line
  restarts the console, and X7 Game runs the hand-over again). If X7 Game
  restarts again and again, hold B and then fix `os/`.
- When `kexec -e` comes back, the script mounts X7GAME again, writes "kexec -e
  returned" to the log and a marker `x7game/kexec-skip-once` there, and
  restarts (`reboot -f`). The next start finds the marker, deletes it, skips the
  hand-over once (state `exec-failed`, logged) and starts X7 Game, so a
  hand-over that fails the same way every time cannot restart the console for
  ever. The start after that tries again. If even `reboot -f` returns, the
  script says so on the screen and waits: hold POWER.

## 8. Troubleshooting

Read `x7game/logs/kexec.log` on X7GAME. It holds, in order: the time (the
console has no clock battery; it is the time kept from the last start), the
file found, whether B was held, the device tree and command line, the files
(`ls -l`), the exact `kexec` command, `MemTotal` and the half of it the kernel
allows, kexec's own output, and the result. Its last line, if
the hand-over went on, is "handing over: X7DATA, then X7GAME are unmounted,
then kexec -e. Nothing more can be logged." Nothing can be written after
that, so a kernel that does not run leaves this as the last line.

| What you see | What it means |
|---|---|
| Log: `kernel is a symbolic link` / `not a regular file` / `is empty` / `kernel is larger than 24 MiB` / `board.dtb does not start with the device tree magic` (a `.dts` source instead of a compiled `.dtb`?) | A file in `os/` was refused. State `bad-files`. X7 Game starts. |
| Log: `cmdline.txt: ... not printable ASCII` / `longer than 500 bytes` (470 with no `board.dtb`) / `first line is empty` | The command line was refused. |
| Log: `note: kexec-tools does not put cmdline.txt into board.dtb` | Both files are there: your kernel reads the command line from the tree's `/chosen/bootargs`, not from `cmdline.txt`. |
| Log: `Modified cmdline: ... root=/dev/mmcblk0p2` | No `board.dtb` and no `root=` in `cmdline.txt`: kexec-tools added X7 Game's own `root=`. |
| Log: `kexec -l failed (exit 1)` with a message | kexec could not load it. State `load-failed`. The message says why (below). |
| Log: `B is held` | You held B. State `skipped-b`. |
| Log: `X7DATA was not closed cleanly` | The last session of your OS left X7DATA dirty. State `data-dirty`: X7 Game starts so that its repair prompt runs first; after the repair the next start hands over again. |
| Log: `the last hand-over came back from kexec -e: skipped this once` | See section 7. State `exec-failed`. The log of the failed try is in `kexec-previous.log`. |
| Log: `x7-keyheld B gave 2` or `127` | No button device, or no `x7-keyheld`: B was not checked and the hand-over went on. |
| Log ends at "handing over" and the screen shows noise, or nothing, or X7 Game's boot page stays | The kernel was loaded and started, and then did not give a picture. See sections 3 and 5. |
| The console restarts itself over and over | `kexec -e` returned and the script rebooted (`reboot -f`), or your kernel panicked and restarts (section 7). Hold B, then check `os/kernel`. |
| The screen stops at "Starting the other OS..." and nothing restarts | Your kernel hangs (or `reboot -f` did not work: the screen says so). Hold POWER to switch off. |

Common kexec messages:

- `Cannot determine the file type of ...`: not an ELF. Use `vmlinux`.
- `ELF exec parse failed`, `ELF exec load failed`: a damaged ELF, or the
  wrong word size or machine.
- `kexec_load failed: Invalid argument`: a segment outside RAM or on top of
  a reserved area, **or an image larger than half of RAM** (the segments'
  memory size, BSS and built-in initramfs included, over half of `MemTotal`:
  the log line `MemTotal:` has the number, about 20 MiB). Compare the ELF's
  load addresses and sizes (`readelf -lW vmlinux`, `MemSiz`; the physical
  address with the top bit cleared) with `/proc/iomem`.
- `Cannot allocate memory` (or a message with "Cannot allocate N bytes"): the
  kernel is too big for what is free (section 5). The exact wording may differ
  between kexec-tools versions.
- `kexec_load failed: Operation not permitted`: not root.
- `kexec_load failed: Function not implemented`: a kernel without `CONFIG_KEXEC`
  (X7 Game's has it).

To see everything kexec-tools does, run the same command by hand with `-d`
(section 4).

## 9. Licences

- The Linux kernel and its patches (including X7 Game's `patches/linux`, the
  board description and the drivers from NZEUS Deck) are **GPL-2.0**. If you
  hand someone a kernel built from X7 Game's sources or patches, you must offer
  them the source of that kernel (the fork at the tag
  `x7game-base-da5f1a22`, X7 Game's patches, and your own changes) under the
  same licence, with the build configuration.
- X7 Game itself (the scripts and tools here, including `S07x7kexec`) is
  **GPL-3.0-or-later**; kexec-tools is **GPL-2.0**; Buildroot is
  GPL-2.0-or-later. Every package of the image keeps its own licence, and
  `make legal-info` in a Buildroot build writes all of them out.
- Your own OS keeps whatever licence you give it. Only a kernel or tools
  built from the sources above carry the obligations above. This is not legal
  advice.

Credits as in the README: NZEUS LAB (NZEUS Deck), Siarhei Volkau
(linux-hichip), and the people who helped bring X7 Game to the V2.7 and V3.0
consoles.

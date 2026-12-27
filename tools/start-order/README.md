# The start's programs, in the order the start uses them

From the kernel to the menu, the console runs three programs of ours again and
again: BusyBox (init and the shell of all start scripts), `x7-early`
(`x7-hwmon`, `x7-padd` and `x7-datapart` in one file) and `x7-frontend`. The
system is a squashfs: it is read from the card and unpacked in blocks of 128
KB, and the program that needs one byte of a block waits for all of it, some 10
to 15 ms. The start uses about 390 KB of these three programs, but in the
order the linker chooses they are spread over nearly all of their 6 MB.

So the linker gets a list for each program (`br2-external/board/r36sx/
start-order/*.order`, a *section ordering file* of GNU ld) that names the
functions and the constants the start uses, and puts those first, side by side.
`br2-external/external.mk` has the switches and says what else is done to these
programs, and why.

**A list that is out of date does no harm.** A name that no longer exists is
ignored, and a new function that is missing in it lies further back, as before:
the start gets a little slower, nothing else. New lists are worth it after a
new version of BusyBox or glibc, or when much of the menu's start has changed.

## Making new lists

1. Build the image without the lists, with the programs' link maps:

       make X7_START_MAPS=/some/folder busybox-rebuild x7-hwmon-rebuild x7-frontend-rebuild all

   BusyBox writes its own map, `busybox_unstripped.map` in its build folder:
   copy it to `/some/folder/busybox.map`.

2. Start that image in QEMU's system emulation (`qemu-system-mipsel -M malta
   -cpu 74Kf`) with the plug-in `touch.c`, until the menu has shown its first
   picture (`/run/x7-menu-up` is there), then end QEMU:

       gcc -O2 -shared -fPIC -I<folder with qemu-plugin.h> -o touch.so touch.c
       qemu-system-mipsel ... -plugin file=touch.so,out=start1,p=.../busybox,p=.../x7-early,p=.../x7-frontend

   The `p=` files are the three programs of that image (`output/target`), byte
   for byte. The kernel is one for the Malta board: the console's version and
   patches with Malta's own drivers, squashfs, exFAT and FAT, uinput, and a
   framebuffer of 640x480 with 16 bits. The menu waits up to 3 s for the
   console's buttons, so make an input device with their name.

   Record more than one kind of start. The lists here come from two: a console
   as it is new, and one in Japanese with the dark theme.

3. Make the lists, and build again without `X7_START_MAPS`:

       for p in busybox x7-early x7-frontend; do
           python3 mkorder.py --until .../x7-frontend ../../br2-external/board/r36sx/start-order/$p.order \
               /some/folder/$p.map:start1 /some/folder/$p.map:start2
       done

   `mkorder.py` prints the blocks the start then needs. With the lists of
   December 2026 these are 6 of BusyBox's 17, 3 of 8 and 7 of 26.

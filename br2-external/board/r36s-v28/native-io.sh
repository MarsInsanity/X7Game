#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
v=$(cd "$(dirname "$0")" && pwd)
cd "${1:?path to completed V28 build}"
test -f vmlinux.uImage
cd "$(mktemp -d ./io-test.XXXXXXXX)"
truncate -s 4M dummy.rom
cat >probe.c <<'EOF'
/* Test init, MIPSsim memory-backed registers only. */
#include <stdio.h>
#include <fcntl.h>
#include <errno.h>
#include <unistd.h>
#include <sys/mount.h>
#include <sys/stat.h>
extern const char *v28_play(void);
int main(void)
{
    mount("devtmpfs", "/dev", "devtmpfs", 0, NULL);
    mount("proc", "/proc", "proc", MS_RDONLY, NULL);
    int k = open("/dev/kmsg", O_WRONLY);
    const char *p = "/dev/snd/pcmC0D0p";
    int c = chown(p, 0, 1000), d = chmod(p, 0620);
    setgid(1000); setuid(1000);
    dprintf(k, "D3 io: BEGIN access %d %d uid %d\n", c,d,getuid());
    usleep(150000);
    dprintf(k, "D3 io: TICK\n");
    for (int i=0; i<7; ++i) {
        dprintf(k, "D3 io: STEP %d\n", i);
        usleep(60000);
        int bat=-1, usb=-1;
        FILE *f=fopen("/proc/v28_adc","r");
        if (f) { fscanf(f,"%d %d", &bat,&usb); fclose(f); }
        dprintf(k,"D3 io: ADC %d %d %d\n",i,bat,usb);
        const char *r = v28_play();
        dprintf(k,"D3 io: RES %d [%s] errno=%d\n",i,r,errno);
        usleep(50000);
    }
    dprintf(k, "D3 io: DONE\n");
    for (;;) pause();
}
EOF
zig cc -target mipsel-linux-musleabi -mcpu=mips32r2+soft_float -msoft-float \
 -Os -static -s -Wl,-z,noexecstack,--gc-sections probe.c ../frontend/fe/sfx.o -lm -o probe
printf 'dir /dev 755 0 0\nnod /dev/console 600 0 0 c 5 1\ndir /proc 555 0 0\nfile /init %s/probe 755 0 0\n' "$PWD" >probe.list
../kernel/usr/gen_init_cpio probe.list >probe.cpio
python3 -B "$v/native-io.py" </dev/null

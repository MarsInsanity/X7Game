// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * ctlprobe - what a process in the box may do with the sound card's
 * control node (/dev/snd/controlC0). tests/sandbox runs it inside a box:
 * the box's own filter must let the reads and asks that opening a pcm
 * costs through to the driver, and refuse the control's writes and
 * state changes with EPERM before the driver sees them. It also proves
 * the filter goes by the ioctl's type: a pcm ioctl ('A') against this
 * descriptor is not the filter's business.
 *
 *   ctlprobe version          SNDRV_CTL_IOCTL_PVERSION     allowed
 *   ctlprobe read             SNDRV_CTL_IOCTL_ELEM_READ    allowed
 *   ctlprobe prefer           SNDRV_CTL_IOCTL_PCM_PREFER_SUBDEVICE  allowed
 *   ctlprobe pcm              SNDRV_PCM_IOCTL_PVERSION (an 'A' request on
 *                             this descriptor: not a control ioctl)
 *   ctlprobe write            SNDRV_CTL_IOCTL_ELEM_WRITE   refused
 *   ctlprobe add              SNDRV_CTL_IOCTL_ELEM_ADD     refused
 *   ctlprobe replace          SNDRV_CTL_IOCTL_ELEM_REPLACE refused
 *   ctlprobe tlvwrite         SNDRV_CTL_IOCTL_TLV_WRITE    refused
 *   ctlprobe lock             SNDRV_CTL_IOCTL_ELEM_LOCK    refused
 *
 * Exit status: 0 the ioctl was taken, 1 refused with EPERM (the box's
 * filter), 2 refused with anything else (the error is on stderr), 3 the
 * node cannot be opened.
 *
 * An EPERM is attributed to the filter, not to a driver, because the
 * tests run this against the stand-in control node of root-tests.sh, a
 * character device of /dev/null's numbers: its ioctl returns ENOTTY,
 * never EPERM, so an EPERM can only come from the seccomp filter. On a
 * real card a driver may also return EPERM (a locked element, say);
 * this helper is not for attributing an EPERM there.
 */
#include <errno.h>
#include <fcntl.h>
#include <sound/asound.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	struct snd_ctl_elem_value ev;
	struct snd_ctl_elem_id id;
	struct snd_ctl_elem_info info;
	struct snd_ctl_tlv tlv;
	int fd, ver, val = 0, r;

	if (argc != 2) {
		fprintf(stderr, "usage: ctlprobe version|read|prefer|pcm|"
			"write|add|replace|tlvwrite|lock\n");
		return 9;
	}
	fd = open("/dev/snd/controlC0", O_RDWR | O_CLOEXEC);
	if (fd < 0) {
		fprintf(stderr, "ctlprobe: open controlC0: %s\n", strerror(errno));
		return 3;
	}
	memset(&ev, 0, sizeof(ev));
	memset(&id, 0, sizeof(id));
	memset(&info, 0, sizeof(info));
	memset(&tlv, 0, sizeof(tlv));
	if (!strcmp(argv[1], "version")) {
		r = ioctl(fd, SNDRV_CTL_IOCTL_PVERSION, &ver);
	} else if (!strcmp(argv[1], "read")) {
		ev.id.iface = SNDRV_CTL_ELEM_IFACE_MIXER;
		snprintf((char *)ev.id.name, sizeof(ev.id.name),
			 "Master Playback Volume");
		r = ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &ev);
	} else if (!strcmp(argv[1], "prefer")) {
		r = ioctl(fd, SNDRV_CTL_IOCTL_PCM_PREFER_SUBDEVICE, &val);
	} else if (!strcmp(argv[1], "pcm")) {
		/* a pcm ioctl ('A') on the control descriptor: the filter
		 * goes by the request's type, so this passes it and the
		 * stand-in driver says ENOTTY */
		r = ioctl(fd, SNDRV_PCM_IOCTL_PVERSION, &ver);
	} else if (!strcmp(argv[1], "write")) {
		r = ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &ev);
	} else if (!strcmp(argv[1], "add")) {
		info.id = ev.id;
		r = ioctl(fd, SNDRV_CTL_IOCTL_ELEM_ADD, &info);
	} else if (!strcmp(argv[1], "replace")) {
		info.id = ev.id;
		r = ioctl(fd, SNDRV_CTL_IOCTL_ELEM_REPLACE, &info);
	} else if (!strcmp(argv[1], "tlvwrite")) {
		tlv.numid = 1;
		tlv.length = 0;
		r = ioctl(fd, SNDRV_CTL_IOCTL_TLV_WRITE, &tlv);
	} else if (!strcmp(argv[1], "lock")) {
		r = ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LOCK, &id);
	} else {
		fprintf(stderr, "ctlprobe: no such check \"%s\"\n", argv[1]);
		close(fd);
		return 9;
	}
	close(fd);
	if (r >= 0)
		return 0;
	if (errno == EPERM)
		return 1;		/* the box's filter refused it */
	fprintf(stderr, "ctlprobe: %s: %s\n", argv[1], strerror(errno));
	return 2;			/* past the filter, past the driver */
}

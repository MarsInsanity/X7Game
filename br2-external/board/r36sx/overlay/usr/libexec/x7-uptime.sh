#!/bin/sh
# X7 Game: the uptime in hundredths of a second, for x7-usb-gadget (which
# writes down when it bound), x7-devopts and x7-usb-transfer (which wait
# 3 s from that). x7-remoted has the same reading in C (uptime_cs), and
# tests/parsers holds them to one table: change them together.
#
# Source it in a subshell: a file cut short can end the shell that reads it.
# No output and a status other than 0 is then "cannot be read".

# x7_up_cs: returns 1 with nothing printed when /proc/uptime cannot be read.
# It never goes backwards, but counts suspend: the shell has no clock that
# does not.
x7_up_cs() {
	read -r up rest 2>/dev/null < /proc/uptime || return 1
	case "$up" in
	*.*)	hi=${up%%.*}; lo=${up#*.} ;;
	*)	hi=$up; lo=0 ;;
	esac
	lo=${lo#0}
	[ -n "$lo" ] || lo=0
	case "$hi" in ''|*[!0-9]*) return 1 ;; esac
	case "$lo" in ''|*[!0-9]*) return 1 ;; esac
	echo $((hi * 100 + lo))
}

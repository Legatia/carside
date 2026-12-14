#!/bin/sh
# Starts carside's programs on the target, each under its security type
# (on -T) and priority (on -p). From the image's post_start, or by hand.
# Below io-sock (21) and sshd, and the work per frame is bounded, so the
# network stays reachable. Run on QNX 8.0 (x86_64, QEMU).
B=${CARSIDE_BIN:-/data/carside/bin}
S=${CARSIDE_SHARE:-/data/carside/share}
P=$S/profiles/model3.ini
SC=$S/scenarios/morning.ini
on -T carbus_t -p 15 $B/carbus $P $SC &
sleep 1
on -T carsim_t -p 12 $B/carsim $P $SC &
on -T carside_act_t -p 14 $B/carside-act $P &
# carsided is started again if it ends: its orders and logbook are files
(
	while true; do
		on -T carsided_t -p 14 $B/carsided $P --state /data/carside
		echo "carsided ended ($?); starting it again" >&2
		sleep 1
	done
) &

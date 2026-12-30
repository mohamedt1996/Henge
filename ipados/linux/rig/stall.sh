#!/bin/bash
# stall.sh SECS: hold every read of the two system disks for SECS, then let them go on
cd /home/user; for d in os sys; do python3 rig/mon.py "block_set_io_throttle $d 0 1 0 0 0 0"; done >/dev/null
sleep $1; for d in os sys; do python3 rig/mon.py "block_set_io_throttle $d 0 0 0 0 0 0"; done >/dev/null

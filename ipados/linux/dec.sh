#!/bin/bash
# decrypt one IPSW image: dec.sh FILE.aea
cd /home/user/droid-vm/unixnu; export LIBLZFSE=/home/user/lz/liblzfse.so PATH=/home/user/lz/bin:$PATH
exec python3 -c 'import sys; from pathlib import Path; sys.path.insert(0,"scripts"); from unixnu import ipsw; print(ipsw.decrypt_aea(Path(sys.argv[1])))' "$1"

#!/bin/bash
# build_native.sh : the small C helpers of the converter, for an Intel Mac from macOS 11 on (the app brings them ready made, so its users need no compiler)
set -e; cd "$(dirname "$0")"; mkdir -p bin; F="-O2 -w -arch x86_64 -mmacosx-version-min=11.0"
so(){ cc $F -shared -fPIC -o "$1" "$2" -lm; }
so converter/hdk/_sh2view.so converter/hdk/sh2view.c; so converter/hdk/_vis.so converter/hdk/vis.c; so converter/hdk/_adx.so converter/hdk/adxdec.c; so converter/hdk/_fit.so converter/hdk/fit.c; so tools/_ima.so tools/ima.c
cc $F -DCHUNK_OFF=84 -DCHUNK_COUNT=88 -DBATCH_OFF=92 -DLIST_OFF=100 -DBASE_OFF=108 -o bin/hdkz tools/hdkz.c; echo ok

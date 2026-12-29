#!/bin/bash
# fastmath.sh PREFIX OUT.o : the software maths of GCC's own library (libgcc, GPL with the runtime exception) in its ARMv5TE version, placed in the ARM9's fast
# memory. The default Thumb library is made for ARMv4T: it has no CLZ and no long multiply, and it ran from main memory.
P=$1; mkdir -p "$(dirname "$2")"; O=$(cd "$(dirname "$2")" && pwd)/$(basename "$2"); T=$(mktemp -d); D=$(dirname "$(${P}gcc -print-libgcc-file-name)")/arm/v5te/softfp/libgcc.a; [ -f "$D" ] || { echo "no $D"; exit 1; }
cd "$T"; ${P}ar x "$D" _arm_addsubsf3.o _arm_muldivsf3.o _arm_cmpsf2.o _arm_fixsfsi.o _arm_fixunssfsi.o _divsi3.o _udivsi3.o _muldi3.o _dvmd_tls.o _clzsi2.o || exit 1
${P}ld -r -o a.o *.o && ${P}objcopy --rename-section .text=.itcm.text,contents,alloc,load,readonly,code a.o "$O"; r=$?; rm -r -- "$T"; exit $r

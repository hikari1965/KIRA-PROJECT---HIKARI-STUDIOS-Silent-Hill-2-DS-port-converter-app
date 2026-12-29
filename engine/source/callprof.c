// HIKARI DEMAKE KIT engine - who calls the slow software maths? GPL-3.0-or-later. Only in sampling builds (-DHDK_SAMPLE + --wrap in the Makefile);
// each wrapped helper counts its return address (16-byte slots), tools/test/prof.py lists the callers.
#ifdef HDK_SAMPLE
#include <nds.h>
u16 g_calls[0x6000];
#define W(f) __attribute__((naked, target("arm"))) void __wrap_##f(void) { asm volatile( \
    "push {r0-r2,r12}\n ldr r0,=g_calls\n bic r1,lr,#0xff000000\n lsr r2,lr,#24\n cmp r2,#2\n movne r1,#0\n lsr r1,r1,#4\n cmp r1,#0x5800\n movcs r1,#0\n" \
    "lsl r1,r1,#1\n ldrh r2,[r0,r1]\n add r2,r2,#1\n strh r2,[r0,r1]\n pop {r0-r2,r12}\n ldr pc,=__real_" #f "\n .ltorg"); }
W(__aeabi_fadd) W(__aeabi_fsub) W(__aeabi_fmul) W(__aeabi_fdiv) W(__aeabi_dmul) W(__aeabi_dadd) W(__aeabi_ddiv) W(__aeabi_f2d) W(__aeabi_i2f) W(sqrtf) W(__aeabi_lmul) W(__aeabi_idiv) W(__aeabi_idivmod) W(__aeabi_uidiv) W(__aeabi_uidivmod) W(__aeabi_ldivmod) W(__aeabi_uldivmod)
#endif

// small MPEG-1 video decoder (mpeg1.c)
#pragma once
#ifdef ARM9
#include <nds.h>
#else
#include <stdint.h>
#include <stdbool.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int32_t s32; typedef int16_t s16;
#endif
#include <malloc.h>
bool m1_open(int w, int h);
void m1_close(void);
void m1_frame(const u8 *d, int n);
void m1_show(u8 *out, const u8 *cube, const u16 *ut, const u16 *vt);
void m1_all(void);
const u8 *m1_yuv(void);

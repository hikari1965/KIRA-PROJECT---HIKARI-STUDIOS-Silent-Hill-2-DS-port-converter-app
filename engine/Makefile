# HIKARI DEMAKE KIT engine / scene viewer (BlocksDS, ARM9 only). source ~/Sources/toolchains/blocksds-env.sh first.
#   make NITROFSDIR=<folder with rooms/rooms.txt + rooms/*.hdr> NAME=<output name>
NAME          ?= HDK_VIEWER
GAME_TITLE    := HIKARI DEMAKE KIT
GAME_SUBTITLE := DS room engine + scene viewer
GAME_AUTHOR   := hikari1965
HDK_VERSION   ?= 0.1
NITROFSDIR    ?= nitrofs
DEFINES       := -DHDK_VERSION=\"$(HDK_VERSION)\" $(EXTRA_DEFINES)
LIBS          := -lmm9 -lnds9
LIBDIRS       += $(BLOCKSDS)/libs/maxmod
LDFLAGS       := -Wl,--wrap=fatInitLookupCache -Wl,--wrap=scanKeys -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=memalign
ifeq ($(findstring HDK_SLOWMATH,$(EXTRA_DEFINES)),)
FASTMATH      := build/fastmath.o
FM_MADE       := $(shell mkdir -p build; bash fastmath.sh $(BLOCKSDS)/../../../toolchain/gcc-arm-none-eabi/bin/arm-none-eabi- $(FASTMATH) 1>&2 && echo ok)
LDFLAGS       += $(if $(FM_MADE),$(FASTMATH))
endif
ifneq ($(findstring HDK_SAMPLE,$(EXTRA_DEFINES)),)
LDFLAGS       += $(foreach f,__aeabi_fadd __aeabi_fsub __aeabi_fmul __aeabi_fdiv __aeabi_dmul __aeabi_dadd __aeabi_ddiv __aeabi_f2d __aeabi_i2f sqrtf __aeabi_lmul __aeabi_idiv __aeabi_idivmod __aeabi_uidiv __aeabi_uidivmod __aeabi_ldivmod __aeabi_uldivmod,-Wl,--wrap=$(f))
endif
include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile

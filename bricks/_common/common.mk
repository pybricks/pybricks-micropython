# SPDX-License-Identifier: MIT
# Copyright (c) 2013, 2014 Damien P. George
# Copyright (c) 2019-2023 The Pybricks Authors

# This file is shared by all bare-metal Arm Pybricks ports.

THIS_MAKEFILE := $(lastword $(MAKEFILE_LIST))
PBTOP := ../$(patsubst %/_common/common.mk,%,$(THIS_MAKEFILE))

# Bricks must specify the following variables in their Makefile

ifeq ($(PB_MCU_FAMILY),)
$(error "PB_MCU_FAMILY is not specified - add it in <hub>/Makefile)
endif

ifeq ($(PB_MCU_FAMILY),STM32)
ifeq ($(PB_MCU_SERIES),)
$(error "PB_MCU_SERIES is not specified - add it in <hub>/Makefile)
else
PB_MCU_SERIES_LCASE = $(subst H,h,$(subst F,f,$(subst L,l,$(PB_MCU_SERIES))))
endif
ifeq ($(PB_CMSIS_MCU),)
$(error "PB_CMSIS_MCU is not specified - add it in <hub>/Makefile")
endif
endif

ifeq ($(PBIO_PLATFORM),)
$(error "PBIO_PLATFORM is not specified - add it in <hub>/Makefile)
endif

# ensure required git submodules checked out
ifeq ("$(wildcard $(PBTOP)/micropython/README.md)","")
$(info GIT cloning micropython submodule)
$(info $(shell cd $(PBTOP) && git submodule update --init micropython))
ifeq ("$(wildcard $(PBTOP)/micropython/README.md)","")
$(error failed)
endif
endif
ifeq ("$(wildcard $(PBTOP)/micropython/lib/micropython-lib/README.md)","")
$(info GIT cloning micropython-lib submodule)
$(info $(shell cd $(PBTOP)/micropython && git submodule update --init lib/micropython-lib))
ifeq ("$(wildcard $(PBTOP)/micropython/lib/micropython-lib/README.md)","")
$(error failed)
endif
endif
ifeq ($(PB_LIB_STM32_HAL),1)
ifeq ("$(wildcard $(PBTOP)/micropython/lib/stm32lib/README.md)","")
$(info GIT cloning stm32lib submodule)
$(info $(shell cd $(PBTOP)/micropython && git submodule update --init lib/stm32lib))
ifeq ("$(wildcard $(PBTOP)/micropython/lib/stm32lib/README.md)","")
$(error failed)
endif
endif
endif
ifeq ($(PB_MCU_FAMILY),STM32)
ifeq ("$(wildcard $(PBTOP)/micropython/lib/CMSIS_6/README.md)","")
$(info GIT cloning CMSIS_6 submodule)
$(info $(shell cd $(PBTOP)/micropython && git submodule update --init lib/CMSIS_6))
ifeq ("$(wildcard $(PBTOP)/micropython/lib/CMSIS_6/README.md)","")
$(error failed)
endif
endif
endif
ifeq ($(PB_LIB_BTSTACK),1)
ifeq ("$(wildcard $(PBTOP)/lib/btstack/README.md)","")
$(info GIT cloning btstack submodule)
$(info $(shell cd $(PBTOP) && git submodule update --checkout --init lib/btstack))
ifeq ("$(wildcard $(PBTOP)/lib/btstack/README.md)","")
$(error failed)
endif
endif
endif
ifeq ($(PB_LIB_STM32_USB_DEVICE),1)
ifeq ("$(wildcard $(PBTOP)/lib/STM32_USB_Device_Library/README.md)","")
$(info GIT cloning STM32_USB_Device_Library submodule)
$(info $(shell cd $(PBTOP) && git submodule update --checkout --init lib/STM32_USB_Device_Library))
ifeq ("$(wildcard $(PBTOP)/lib/STM32_USB_Device_Library/README.md)","")
$(error failed)
endif
endif
endif
ifeq ($(PB_LIB_UMM_MALLOC),1)
ifeq ("$(wildcard $(PBTOP)/lib/umm_malloc/README.md)","")
$(info GIT cloning umm_malloc submodule)
$(info $(shell cd $(PBTOP) && git submodule update --checkout --init lib/umm_malloc))
ifeq ("$(wildcard $(PBTOP)/lib/umm_malloc/README.md)","")
$(error failed)
endif
endif
endif

# lets micropython make files work with external files
USER_C_MODULES = $(PBTOP)

include $(PBTOP)/micropython/py/mkenv.mk

# Include common frozen modules.
ifeq ($(PB_FROZEN_MODULES),1)
FROZEN_MANIFEST ?= manifest.py
endif

# qstr definitions (must come before including py.mk)
QSTR_DEFS = $(PBTOP)/bricks/_common/qstrdefs.h
QSTR_GLOBAL_DEPENDENCIES = $(PBTOP)/bricks/_common/mpconfigport.h

# MicroPython feature configurations
MICROPY_ROM_TEXT_COMPRESSION ?= 1

# include py core make definitions
include $(TOP)/py/py.mk
include $(TOP)/extmod/extmod.mk

# MICROPY_VFS_ROM is enabled so that py/persistentcode.c can reference the
# bytecode and string data of a downloaded program in place instead of copying
# it to the heap. MICROPY_VFS is not enabled, so the VfsRom object and its file
# wrapper are never registered and the linker discards all of their code. Drop
# the translation units entirely so that their qstrs are not added either.
UNUSED_EXTMOD_SRC_C = extmod/vfs_rom.c extmod/vfs_rom_file.c
PY_O := $(filter-out $(addprefix $(BUILD)/,$(UNUSED_EXTMOD_SRC_C:.c=.o)), $(PY_O))
SRC_QSTR := $(filter-out $(UNUSED_EXTMOD_SRC_C), $(SRC_QSTR))

INC += -I.
INC += -I$(TOP)
ifeq ($(PB_MCU_FAMILY),STM32)
INC += -I$(TOP)/lib/CMSIS_6/CMSIS/Core/Include
INC += -I$(TOP)/lib/stm32lib/CMSIS/STM32$(PB_MCU_SERIES)xx/Include
endif
ifeq ($(PB_LIB_STM32_HAL),1)
INC += -I$(TOP)/lib/stm32lib/STM32$(PB_MCU_SERIES)xx_HAL_Driver/Inc
endif
INC += -I$(PBTOP)/lib/lego
INC += -I$(PBTOP)/lib/lwrb/src/include
INC += -I$(PBTOP)/lib/pbio/include
INC += -I$(PBTOP)/lib/pbio/platform/$(PBIO_PLATFORM)
INC += -I$(PBTOP)/lib/pbio
ifeq ($(PB_LIB_BLUENRG),1)
INC += -I$(PBTOP)/lib/BlueNRG-MS/includes
endif
ifeq ($(PB_LIB_BLE5STACK),1)
INC += -I$(PBTOP)/lib/ble5stack/central
endif
ifeq ($(PB_LIB_BTSTACK),1)
# BTstack includes "btstack_config.h" by that fixed name; ours lives with the
# driver and is shared by every platform.
INC += -I$(PBTOP)/lib/pbio/drv/bluetooth
INC += -I$(PBTOP)/lib/btstack/chipset/cc256x
INC += -I$(PBTOP)/lib/btstack/src
ifeq ($(PB_MCU_FAMILY),native)
INC += -I$(PBTOP)/lib/btstack/platform/posix
INC += -I$(PBTOP)/lib/btstack/platform/embedded
INC += -I$(PBTOP)/lib/btstack/3rd-party/tinydir
INC += -I$(PBTOP)/lib/btstack/3rd-party/rijndael
INC += -I$(PBTOP)/lib/btstack/3rd-party/micro-ecc
INC += -I$(PBTOP)/lib/btstack/chipset/bcm
INC += -I$(PBTOP)/lib/btstack/chipset/intel
INC += -I$(PBTOP)/lib/btstack/chipset/realtek
INC += -I$(PBTOP)/lib/btstack/chipset/zephyr
ifneq ($(CI_MODE),1)
INC += $(shell pkg-config libusb-1.0 --cflags)
endif
endif
endif
ifeq ($(PB_LIB_LSM6DS3TR_C),1)
INC += -I$(PBTOP)/lib/lsm6ds3tr_c_STdC/driver
endif
ifeq ($(PB_LIB_STM32_USB_DEVICE),1)
INC += -I$(PBTOP)/lib/STM32_USB_Device_Library/Core/Inc/
endif
ifeq ($(PB_MCU_FAMILY),TIAM1808)
INC += -I$(PBTOP)/lib/pbio/platform/ev3/osek
INC += -I$(PBTOP)/lib/tiam1808
INC += -I$(PBTOP)/lib/tiam1808/tiam1808
INC += -I$(PBTOP)/lib/tiam1808/tiam1808/hw
INC += -I$(PBTOP)/lib/tiam1808/tiam1808/armv5
INC += -I$(PBTOP)/lib/tiam1808/tiam1808/armv5/am1808
endif
INC += -I$(PBTOP)
INC += -I$(BUILD)

GIT = git
ZIP = zip
DFU = $(TOP)/tools/dfu.py
PYDFU = $(TOP)/tools/pydfu.py
FLASH = $(PYTHON) $(PBTOP)/tools/flash
METADATA = $(PBTOP)/tools/metadata.py
MEDIA_CONVERT = $(PBTOP)/lib/pbio/src/image/media.py
FONT_CONVERT = $(PBTOP)/lib/pbio/src/image/fontconvert.py
CREDITS_CONVERT = $(PBTOP)/bricks/ev3/make_credits.py

ifeq ($(PB_MCU_FAMILY),native)
UNAME_S := $(shell uname -s)
LD = $(CC)
ifeq ($(CI_MODE),1)
CFLAGS += -DPBDRV_CONFIG_RUN_ON_CI
endif
CFLAGS += $(INC) -Wall -Werror -Wdouble-promotion -Wfloat-conversion -std=gnu99 $(COPT) -D_GNU_SOURCE
# The virtual hub compiles programs at runtime, from any working directory.
CFLAGS += -DPBSYS_HMI_VIRTUAL_COMPILER='"$(abspath $(PBTOP)/tools/compile.py)"'
# Newer glibc math.h no longer exposes __uint32_t/__int32_t used by fdlibm.h.
$(BUILD)/lib/libm/%.o: CFLAGS += -include sys/types.h
ifeq ($(UNAME_S),Linux)
LDFLAGS += -Wl,-Map=$@.map,--cref -Wl,--gc-sections
else ifeq ($(UNAME_S),Darwin)
LDFLAGS += -Wl,-map,$@.map -Wl,-dead_strip
endif
LIBS = -lm
ifeq ($(PB_LIB_BTSTACK),1)
ifneq ($(CI_MODE),1)
LIBS += $(shell pkg-config libusb-1.0 --libs)
endif
endif
else # end native, begin embedded
CROSS_COMPILE ?= arm-none-eabi-
ifeq ($(PB_MCU_FAMILY),STM32)
CFLAGS_MCU_F0 = -mthumb -mtune=cortex-m0 -mcpu=cortex-m0 -msoft-float
CFLAGS_MCU_F4 = -mthumb -mtune=cortex-m4 -mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard
CFLAGS_MCU_L4 = -mthumb -mtune=cortex-m4 -mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard
CFLAGS_MCU_H5 = -mthumb -mtune=cortex-m33 -mcpu=cortex-m33 -mfpu=fpv5-sp-d16 -mfloat-abi=hard
CFLAGS_MCU = $(CFLAGS_MCU_$(PB_MCU_SERIES))
else
ifeq ($(PB_MCU_FAMILY),AT91SAM7)
CFLAGS_MCU = -mthumb -mthumb-interwork -mtune=arm7tdmi -mcpu=arm7tdmi -msoft-float
else
ifeq ($(PB_MCU_FAMILY),TIAM1808)
CFLAGS_MCU = -mcpu=arm926ej-s -Dgcc -Dam1808
else
$(error unsupported PB_MCU_FAMILY)
endif
endif
endif

CFLAGS_WARN = -Wall -Werror -Wextra -Wno-unused-parameter -Wno-maybe-uninitialized
CFLAGS += $(INC) -std=c11 -nostdlib -fshort-enums $(CFLAGS_MCU) $(CFLAGS_WARN) $(COPT) $(CFLAGS_EXTRA)
$(BUILD)/lib/libm/%.o: CFLAGS += -Wno-sign-compare

# assembler flags
AFLAGS += $(filter -mcpu=%,$(CFLAGS_MCU))

# linker scripts
LD_FILES = $(PBTOP)/lib/pbio/platform/$(PBIO_PLATFORM)/platform.ld
ifeq ($(PB_MCU_FAMILY),STM32)
LD_FILES += $(PBTOP)/lib/pbio/platform/arm_common.ld
endif

LDFLAGS = $(addprefix -T,$(LD_FILES)) -Wl,-Map=$@.map -Wl,--cref -Wl,--gc-sections
ifeq ($(PB_MCU_FAMILY),TIAM1808)
# "nmagic" mode
# This option (with a legacy name) is used to disable page alignment of sections,
# which makes the resulting ELF file smaller as padding will be eliminated.
LDFLAGS += -n
endif

SUPPORTS_HARDWARE_FP_SINGLE = 0
ifeq ($(PB_MCU_FAMILY),STM32)
ifeq ($(PB_MCU_SERIES),$(filter $(PB_MCU_SERIES),F4 L4))
SUPPORTS_HARDWARE_FP_SINGLE = 1
endif
endif

# avoid doubles
CFLAGS += -fsingle-precision-constant -Wdouble-promotion

endif # end embedded, begin common

# Tune for Debugging or Optimization
ifeq ($(COVERAGE), 1)
COPT = -O0
CFLAGS += --coverage -fprofile-arcs -ftest-coverage
LDFLAGS += --coverage
else ifeq ($(DEBUG), 1)

# If we are building nativly, -O0 makes step debugging work better. But for
# embedded targets, -Os is needed just to get the firmware to fit on the device.
ifeq ($(PB_MCU_FAMILY),native)
COPT = -O0
else
COPT = -Os
endif

CFLAGS += -ggdb
else
COPT = -Os
CFLAGS += -DNDEBUG -flto=auto
endif

CFLAGS += -fdata-sections -ffunction-sections

ifeq ($(PB_MCU_FAMILY),STM32)
# Required for STM32 library
CFLAGS += -D$(PB_CMSIS_MCU)
# Required by pbio drivers
CFLAGS += -DSTM32_H='<stm32$(PB_MCU_SERIES_LCASE)xx.h>'
CFLAGS += -DSTM32_HAL_H='<stm32$(PB_MCU_SERIES_LCASE)xx_hal.h>'
ifeq ($(PB_MCU_SERIES),$(filter $(PB_MCU_SERIES),F4 H5))
CFLAGS += -DSTM32_HAL_PCD_EX_H='<stm32$(PB_MCU_SERIES_LCASE)xx_hal_pcd_ex.h>'
CFLAGS += -DSTM32_LL_RCC_H='<stm32$(PB_MCU_SERIES_LCASE)xx_ll_rcc.h>'
CFLAGS += -DSTM32_LL_USART_H='<stm32$(PB_MCU_SERIES_LCASE)xx_ll_usart.h>'
endif
endif

LIBS += "$(shell $(CC) $(CFLAGS) -print-libgcc-file-name)"

# Sources and libraries common to all pybricks bricks

include $(PBTOP)/bricks/_common/sources.mk

# Extra core MicroPython files

# NB: Since we are using MicroPython's build system, files in the micropython/
# directory have the micropython/ prefix excluded. It is very important to do
# it that way since there is special handling of certain files that will break
# if we don't do it this way. So we need to be very careful about name clashes
# between the top level directory and the micropython/ subdirectory.

PY_EXTRA_SRC_C = $(addprefix shared/,\
	runtime/interrupt_char.c \
	runtime/pyexec.c \
	runtime/stdout_helpers.c \
	)

ifeq ($(PB_MCU_FAMILY),native)
PY_EXTRA_SRC_C += $(addprefix shared/,\
	runtime/gchelper_generic.c \
	runtime/sys_stdio_mphal.c \
	)
PY_EXTRA_SRC_C += $(addprefix bricks/virtualhub/,\
	pbio_os_hook.c \
	)
else
PY_EXTRA_SRC_C += $(addprefix shared/,\
	libc/string0.c \
	runtime/gchelper_native.c \
	runtime/sys_stdio_mphal.c \
	)
endif

ifneq ($(PBIO_PLATFORM),move_hub)
# to avoid adding unused root pointers
PY_EXTRA_SRC_C += shared/readline/readline.c
endif

PY_EXTRA_SRC_C += $(addprefix bricks/_common/,\
	micropython.c \
	mphalport.c \
	)

# Not all MCUs support thumb2 instructions.
ifeq ($(PB_MCU_FAMILY),native)
SRC_S +=
else ifeq ($(PB_MCU_SERIES),$(filter $(PB_MCU_SERIES),AT91SAM7 F0 TIAM1808))
SRC_S += shared/runtime/gchelper_thumb1.s
else
SRC_S += shared/runtime/gchelper_thumb2.s
endif

# Skipping uart_irda_cir.c, gpio_v2.c, and hsi2c.c usbphyGS70.c, which
# partially overlap with uart.c, gpio.c, and i2c.c, usbphyGS70.c
TI_AM1808_SRC_C = $(addprefix lib/tiam1808/,\
	drivers/cppi41dma.c \
	drivers/cpsw.c \
	drivers/dmtimer.c \
	drivers/ecap.c \
	drivers/edma.c \
	drivers/ehrpwm.c \
	drivers/emifa.c \
	drivers/gpio.c \
	drivers/gpmc.c \
	drivers/hs_mmcsd.c \
	drivers/i2c.c \
	drivers/mcasp.c \
	drivers/mcspi.c \
	drivers/mdio.c \
	drivers/pruss.c \
	drivers/psc.c \
	drivers/rtc.c \
	drivers/spi.c \
	drivers/syscfg.c \
	drivers/timer.c \
	drivers/uart.c \
	drivers/usb.c \
	drivers/usbphyGS60.c \
	drivers/watchdog.c \
	system_config/armv5/am1808/interrupt.c \
	system_config/armv5/gcc/cp15.c \
	system_config/armv5/gcc/cpu.c \
	)

TI_AM1808_SRC_C += $(addprefix lib/pbio/drv/uart/uart_ev3_pru_lib/,\
	pru.c \
	suart_api.c \
	suart_utils.c \
	)

EV3_SRC_S = $(addprefix lib/pbio/platform/ev3/,\
	exceptionhandler.S \
	start.S \
	)

# STM32 Bluetooth stack

BLUENRG_SRC_C = $(addprefix lib/BlueNRG-MS/hci/,\
	controller/bluenrg_gap_aci.c \
	controller/bluenrg_gatt_aci.c \
	controller/bluenrg_hal_aci.c \
	controller/bluenrg_l2cap_aci.c \
	controller/bluenrg_updater_aci.c \
	hci_le.c \
	)

# TI Bluetooth stack

BLE5STACK_SRC_C = $(addprefix lib/ble5stack/central/,\
	att.c \
	gap.c \
	gatt.c \
	hci_ext.c \
	hci.c \
	util.c \
	)

# BlueKitchen Bluetooth stack

BTSTACK_SRC_C = $(addprefix lib/btstack/src/,\
	ad_parser.c \
	btstack_audio.c \
	btstack_base64_decoder.c \
	btstack_crypto.c \
	btstack_hid_parser.c \
	btstack_linked_list.c \
	btstack_memory_pool.c \
	btstack_memory.c \
	btstack_ring_buffer.c \
	btstack_run_loop.c \
	btstack_slip.c \
	btstack_tlv.c \
	btstack_util.c \
	hci_cmd.c \
	hci_dump.c \
	hci_transport_em9304_spi.c \
	hci_transport_h4.c \
	hci_transport_h5.c \
	hci.c \
	l2cap_signaling.c \
	l2cap.c \
	)

BTSTACK_BLE_SRC_C += $(addprefix lib/btstack/src/ble/,\
	att_db_util.c \
	att_db.c \
	att_dispatch.c \
	att_server.c \
	gatt_client.c \
	gatt-service/device_information_service_server.c \
	gatt-service/nordic_spp_service_server.c \
	le_device_db_memory.c \
	sm.c \
	)

BTSTACK_SRC_C += $(addprefix lib/btstack/chipset/cc256x/,\
	btstack_chipset_cc256x.c \
	)

# Bluetooth Classic profiles. Each requires ENABLE_CLASSIC in the platform
# btstack_config.h, but ENABLE_CLASSIC on its own needs none of these sources:
# peer-to-peer messaging talks L2CAP, which is already in the base sources.
ifneq ($(filter 1,$(PB_LIB_BTSTACK_CLASSIC_HID) $(PB_LIB_BTSTACK_CLASSIC_HOST)),)
# SDP, needed by both profiles below: to be found by an outside device, and,
# for HID, to fetch the report descriptor from it.
BTSTACK_SRC_C += $(addprefix lib/btstack/src/classic/,\
	sdp_client.c \
	sdp_server.c \
	sdp_util.c \
	)
endif

# HID host, for Bluetooth Classic gamepads.
ifeq ($(PB_LIB_BTSTACK_CLASSIC_HID),1)
BTSTACK_SRC_C += $(addprefix lib/btstack/src/classic/,\
	hid_host.c \
	)
endif

# RFCOMM/SPP serial server, for the connection from a host computer. Hubs that
# reach the host over BLE instead do not need it.
ifeq ($(PB_LIB_BTSTACK_CLASSIC_HOST),1)
BTSTACK_SRC_C += $(addprefix lib/btstack/src/classic/,\
	rfcomm.c \
	spp_server.c \
	)
endif

# libusb-specific BTStack sources for virtual_hub
ifeq ($(PB_MCU_FAMILY),native)
BTSTACK_SRC_C += $(addprefix lib/btstack/,\
	platform/libusb/hci_transport_h2_libusb.c \
	platform/posix/hci_dump_posix_stdout.c \
	chipset/zephyr/btstack_chipset_zephyr.c \
	chipset/realtek/btstack_chipset_realtek.c \
	chipset/bcm/btstack_chipset_bcm.c \
	chipset/intel/btstack_chipset_intel_firmware.c \
	3rd-party/rijndael/rijndael.c \
	3rd-party/micro-ecc/uECC.c \
	)
# Suppress warnings about the parts of this file that the features we enable
# do not reach, such as the SCO paths.
$(BUILD)/lib/btstack/platform/libusb/hci_transport_h2_libusb.o: CFLAGS += -Wno-unused-variable -Wno-unused-function
endif

# STM32 HAL

CFLAGS += -DUSE_FULL_LL_DRIVER

STM32_HAL_SRC_C = $(addprefix lib/stm32lib/STM32$(PB_MCU_SERIES)xx_HAL_Driver/Src/,\
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_adc_ex.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_adc.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_cortex.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_dac_ex.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_dac.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_dma_ex.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_dma.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_flash_ex.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_flash.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_fmpi2c.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_gpio.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_i2c.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_icache.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_pcd_ex.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_pcd.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_pwr_ex.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_rcc_ex.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_rcc.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_rng.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_spi.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_tim_ex.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_tim.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_uart_ex.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_uart.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal_xspi.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_hal.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_ll_lpuart.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_ll_rcc.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_ll_usart.c \
	stm32$(PB_MCU_SERIES_LCASE)xx_ll_usb.c \
	)

# some HAL drivers are not available on all MCUs
ifeq ($(PB_MCU_SERIES),F0)
STM32_HAL_SRC_C := $(filter-out %xx_hal_rng.c, $(STM32_HAL_SRC_C))
endif
ifeq ($(PB_MCU_SERIES),F4)
STM32_HAL_SRC_C := $(filter-out %xx_hal_uart_ex.c, $(STM32_HAL_SRC_C))
endif
ifneq ($(PB_MCU_SERIES),F4)
STM32_HAL_SRC_C := $(filter-out %xx_hal_fmpi2c.c, $(STM32_HAL_SRC_C))
endif
ifneq ($(PB_MCU_SERIES),H5)
STM32_HAL_SRC_C := $(filter-out %xx_hal_dma_ex.c, $(STM32_HAL_SRC_C))
STM32_HAL_SRC_C := $(filter-out %xx_hal_icache.c, $(STM32_HAL_SRC_C))
STM32_HAL_SRC_C := $(filter-out %xx_hal_xspi.c, $(STM32_HAL_SRC_C))
endif
ifneq ($(PB_MCU_SERIES),L4)
STM32_HAL_SRC_C := $(filter-out %xx_ll_lpuart.c, $(STM32_HAL_SRC_C))
endif
ifneq ($(PB_LIB_STM32_USB_DEVICE),1)
STM32_HAL_SRC_C := $(filter-out %xx_hal_pcd_ex.c, $(STM32_HAL_SRC_C))
STM32_HAL_SRC_C := $(filter-out %xx_hal_pcd.c, $(STM32_HAL_SRC_C))
STM32_HAL_SRC_C := $(filter-out %xx_ll_usb.c, $(STM32_HAL_SRC_C))
endif

# STM32 IMU Library

LSM6DS3TR_C_SRC_C = lib/lsm6ds3tr_c_STdC/driver/lsm6ds3tr_c_reg.c

# STM32 USB Device library

SRC_STM32_USB_DEV = $(addprefix lib/STM32_USB_Device_Library/,\
	Core/Src/usbd_core.c \
	Core/Src/usbd_ctlreq.c \
	Core/Src/usbd_ioreq.c \
	)

ifeq ($(PB_LIB_STM32_USB_DEVICE),1)
	INC += -I$(PBTOP)/lib/pbio/drv/usb/stm32_usbd
endif

SRC_STM32_USB_DEV += $(addprefix lib/pbio/drv/usb/stm32_usbd/,\
	usbd_conf.c \
	usbd_desc.c \
	usbd_pybricks.c \
	)

# umm_malloc library

SRC_UMM_MALLOC = lib/umm_malloc/src/umm_malloc.c

ifeq ($(PB_LIB_UMM_MALLOC),1)
CFLAGS += -I$(PBTOP)/lib/umm_malloc/src
endif

# NXT OS

NXOS_SRC_C = $(addprefix lib/pbio/platform/nxt/nxos/,\
	_abort.c \
	assert.c \
	drivers/_uart.c \
	drivers/aic.c \
	drivers/i2c_memory.c \
	drivers/i2c.c \
	drivers/motors.c \
	drivers/radar.c \
	drivers/rs485.c \
	drivers/sensors.c \
	interrupts.c \
	lock.c \
	util.c \
	)

NXOS_SRC_S = $(addprefix lib/pbio/platform/nxt/nxos/,\
	irq.s \
	)

ifneq ($(PB_MCU_FAMILY),TIAM1808)
SRC_S += lib/pbio/platform/$(PBIO_PLATFORM)/startup.s
endif

vpath %.bmp $(PBTOP)
vpath %.jpg $(PBTOP)
vpath %.png $(PBTOP)
vpath %.svg $(PBTOP)
MEDIA_SRC = $(sort $(addprefix lib/pbio/src/image/media/,\
	lms2012/_app_ir_control_12.bmp \
	lms2012/_app_ir_control_34.bmp \
	lms2012/_app_motor_control_ad.bmp \
	lms2012/_app_motor_control_bc.bmp \
	lms2012/_port_view_empty.bmp \
	lms2012/_port_view_ev3_color_ambient.bmp \
	lms2012/_port_view_ev3_color_color.bmp \
	lms2012/_port_view_ev3_color_reflection.bmp \
	lms2012/_port_view_ev3_gyro.bmp \
	lms2012/_port_view_ev3_ir_beacon.bmp \
	lms2012/_port_view_ev3_ir_button.bmp \
	lms2012/_port_view_ev3_ir_proximity.bmp \
	lms2012/_port_view_ev3_motor_large.bmp \
	lms2012/_port_view_ev3_motor_medium.bmp \
	lms2012/_port_view_ev3_touch.bmp \
	lms2012/_port_view_ev3_ultrasonic.bmp \
	lms2012/_port_view_nxt_i2c.bmp \
	lms2012/_port_view_nxt_temperature.bmp \
	lms2012/_port_view_p0_bottom.bmp \
	lms2012/_port_view_p0_top.bmp \
	lms2012/_port_view_p1.bmp \
	lms2012/_port_view_p2.bmp \
	lms2012/_port_view_p3.bmp \
	lms2012/_port_view_p4.bmp \
	lms2012/_port_view_pa.bmp \
	lms2012/_port_view_pb.bmp \
	lms2012/_port_view_pc.bmp \
	lms2012/_port_view_pd.bmp \
	ui/_accept24.svg \
	ui/_accept24_fill.svg \
	ui/_bt_host.svg \
	ui/_off20.svg \
	ui/_gamepad_small.svg \
	ui/_port_view_nxt_color_ambient.svg \
	ui/_port_view_nxt_color_color.svg \
	ui/_port_view_nxt_color_reflection.svg \
	ui/_port_view_nxt_energy_meter.svg \
	ui/_port_view_nxt_light_ambient.svg \
	ui/_port_view_nxt_light_reflection.svg \
	ui/_port_view_nxt_sound.svg \
	ui/_port_view_nxt_ultrasonic.svg \
	ui/_pybricks_join.png \
	ui/_reject24.svg \
	ui/_reject24_fill.svg \
	ui/_rotate_ccw18.svg \
	ui/_rotate_cw18.svg \
	ui/_usb_host.svg \
	ui/_wrench17.svg \
	))
MEDIA_GEN_C = $(patsubst lib/pbio/src/image/media/%, $(BUILD)/media/%.c, $(basename $(MEDIA_SRC)))

ifeq ($(PB_MEDIA),1)
PYBRICKS_PYBRICKS_SRC_C += $(BUILD)/pb_type_image_attributes.c
PBIO_SRC_C += $(MEDIA_GEN_C)
PBIO_SRC_C += $(BUILD)/hmi_lcd_ui_credits.c
endif

ifeq ($(PB_FONTS),1)
PBIO_SRC_C += $(BUILD)/font_liberationsans_regular_14.c
PBIO_SRC_C += $(BUILD)/font_terminus_normal_16.c
PBIO_SRC_C += $(BUILD)/font_mono_8x5_8.c
endif

OBJ = $(PY_O)
OBJ += $(addprefix $(BUILD)/, $(SRC_S:.s=.o))
OBJ += $(addprefix $(BUILD)/, $(PY_EXTRA_SRC_C:.c=.o))
OBJ += $(addprefix $(BUILD)/, $(PYBRICKS_PYBRICKS_SRC_C:.c=.o))

OBJ += $(addprefix $(BUILD)/, $(LWRB_SRC_C:.c=.o))
OBJ += $(addprefix $(BUILD)/, $(PBIO_SRC_C:.c=.o))
OBJ += $(addprefix $(BUILD)/, $(SRC_LIBM:.c=.o))

ifeq ($(PB_LIB_BLUENRG),1)
OBJ += $(addprefix $(BUILD)/, $(BLUENRG_SRC_C:.c=.o))
endif

ifeq ($(PB_LIB_BLE5STACK),1)
OBJ += $(addprefix $(BUILD)/, $(BLE5STACK_SRC_C:.c=.o))
endif

ifeq ($(PB_LIB_BTSTACK),1)
ifneq ($(CI_MODE),1)
OBJ += $(addprefix $(BUILD)/, $(BTSTACK_SRC_C:.c=.o))
OBJ += $(addprefix $(BUILD)/, $(BTSTACK_BLE_SRC_C:.c=.o))
$(BUILD)/lib/btstack/%.o: CFLAGS += -Wno-error
endif
endif

ifeq ($(PB_LIB_STM32_HAL),1)
OBJ += $(addprefix $(BUILD)/, $(STM32_HAL_SRC_C:.c=.o))
$(BUILD)/lib/stm32lib/%.o: CFLAGS += -Wno-sign-compare
# define external oscillator frequency
ifeq ($(PB_MCU_EXT_OSC_HZ),)
$(error "PB_MCU_EXT_OSC_HZ is not specified - add it in <hub>/Makefile)
else
CFLAGS += -DHSE_VALUE=$(PB_MCU_EXT_OSC_HZ)
endif
endif

ifeq ($(PB_LIB_LSM6DS3TR_C),1)
OBJ += $(addprefix $(BUILD)/, $(LSM6DS3TR_C_SRC_C:.c=.o))
endif

ifeq ($(PB_LIB_STM32_USB_DEVICE),1)
OBJ += $(addprefix $(BUILD)/, $(SRC_STM32_USB_DEV:.c=.o))
$(BUILD)/lib/STM32_USB_Device_Library/%.o: CFLAGS += -Wno-sign-compare
endif

ifeq ($(PB_LIB_UMM_MALLOC),1)
OBJ += $(addprefix $(BUILD)/, $(SRC_UMM_MALLOC:.c=.o))
endif

ifeq ($(PB_LIB_PICOTTS),1)
PICOTTS_SRC_C = $(patsubst $(PBTOP)/%,%,$(wildcard $(PBTOP)/lib/picotts/*.c))
OBJ += $(addprefix $(BUILD)/, $(PICOTTS_SRC_C:.c=.o))
# Third-party code: own C standard, no warnings, no LTO (avoids link-time
# warnings in Pico being treated as errors).
# Pico's sqrt/exp calls go to single precision wrappers in picopal_ev3.c,
# renamed so they do not replace libm for the rest of the firmware.
$(BUILD)/lib/picotts/%.o: CFLAGS += -I$(PBTOP)/lib/picotts/compat -std=gnu99 -w -Wno-error -fno-lto \
	-Dsqrt=pb_picotts_sqrt -Dexp=pb_picotts_exp
CFLAGS += -DPB_LIB_PICOTTS=1 -I$(PBTOP)/lib/picotts
# Speech data (Pico voices) is stored after the firmware when building with
# PB_SPEECH_DATA=1. It is downloaded and verified on first use; without it,
# speaker.say() raises an error. The order must match the voice table in
# lib/picotts/pb_picotts.c (two files per language).
ifeq ($(PB_SPEECH_DATA),1)
EV3_EXTRA_FILES = $(addprefix $(PBTOP)/lib/picotts/lang/,\
	en-GB_ta.bin \
	en-GB_kh0_sg.bin \
	de-DE_ta.bin \
	de-DE_gl0_sg.bin \
	)
$(PBTOP)/lib/picotts/lang/%.bin:
	$(Q)$(PYTHON) $(PBTOP)/lib/picotts/lang/fetch.py $@
endif
ifdef PB_SPEECH_DEFAULT_LANGUAGE
CFLAGS += -DPB_SPEECH_DEFAULT_LANGUAGE='"$(PB_SPEECH_DEFAULT_LANGUAGE)"'
endif
endif

ifeq ($(PB_LIB_FATFS),1)
FATFS_SRC_C = lib/fatfs/ff.c lib/fatfs/ffunicode.c
OBJ += $(addprefix $(BUILD)/, $(FATFS_SRC_C:.c=.o))
$(BUILD)/lib/fatfs/%.o: CFLAGS += -w -Wno-error
CFLAGS += -I$(PBTOP)/lib/fatfs
endif

ifeq ($(PBIO_PLATFORM),nxt)
OBJ += $(addprefix $(BUILD)/, $(NXOS_SRC_C:.c=.o))
OBJ += $(addprefix $(BUILD)/, $(NXOS_SRC_S:.s=.o))
endif

ifeq ($(PB_MCU_FAMILY),TIAM1808)
OBJ += $(addprefix $(BUILD)/, $(TI_AM1808_SRC_C:.c=.o))
OBJ += $(addprefix $(BUILD)/, $(EV3_SRC_S:.S=.o))
$(addprefix $(BUILD)/, $(EV3_SRC_S:.S=.o)): CFLAGS += -D__ASSEMBLY__
OBJ += $(BUILD)/pru_suart.bin.o
OBJ += $(BUILD)/pru_ledpwm.bin.o
endif

# List of sources for qstr extraction
SRC_QSTR += $(PY_EXTRA_SRC_C) $(PYBRICKS_PYBRICKS_SRC_C)
# Append any auto-generated sources that are needed by sources listed in SRC_QSTR
SRC_QSTR_AUTO_DEPS +=

ifneq ($(FROZEN_MANIFEST),)
CFLAGS += -DMICROPY_QSTR_EXTRA_POOL=mp_qstr_frozen_const_pool
CFLAGS += -DMICROPY_MODULE_FROZEN_MPY
MPY_TOOL_FLAGS += -mlongint-impl none
endif

ifneq ($(PB_MCU_FAMILY),native)
# Main firmware build targets
TARGETS := $(BUILD)/firmware.zip
else
TARGETS := $(BUILD)/pybricks-virtualhub
endif

all: $(TARGETS)

# handle BTStack .gatt files

ifeq ($(PB_LIB_BTSTACK),1)

GATT_FILES := $(addprefix lib/pbio/drv/bluetooth/,\
	pybricks_service.gatt \
	)

GATT_H_FILES := $(addprefix $(BUILD)/genhdr/, $(notdir $(GATT_FILES:.gatt=.h)))

$(BUILD)/lib/pbio/drv/bluetooth/bluetooth_btstack.o: $(GATT_H_FILES)

$(BUILD)/genhdr/%.h: $(PBTOP)/lib/pbio/drv/bluetooth/%.gatt
	$(Q)$(PYTHON) $(PBTOP)/lib/btstack/tool/compile_gatt.py $< $@

endif

# Short git hash of this repository (pybricks-micropython, not the MicroPython
# submodule), made available to pbio code via a generated header.
PYBRICKS_GIT_HASH := $(shell $(GIT) rev-parse --short HEAD)

ifeq ($(MICROPY_GIT_TAG),)
# CI builds use build number + git hash as tag/firmware version
export MICROPY_GIT_TAG := local-build-$(shell $(GIT) describe --tags --dirty --always --exclude "@pybricks/*")
export MICROPY_GIT_HASH := $(PYBRICKS_GIT_HASH)
endif
FW_VERSION := $(MICROPY_GIT_TAG)

$(BUILD)/pbio_version_hash.h: FORCE
	$(Q)$(MKDIR) -p $(dir $@)
	$(Q)echo '#define PBIO_VERSION_HASH "$(PYBRICKS_GIT_HASH)"' > $@.tmp
	$(Q)if cmp -s $@.tmp $@ 2>/dev/null; then rm $@.tmp; else echo "GEN $@"; mv $@.tmp $@; fi

$(OBJ): | $(BUILD)/pbio_version_hash.h

$(info PLATFORM: $(PBIO_PLATFORM) VERSION: $(FW_VERSION))

ifeq ($(PB_MCU_FAMILY),STM32)
FW_SECTIONS := -j .isr_vector -j .text -j .data -j .name
else
FW_SECTIONS :=
endif

# Force media list regeneration if list of media sources changed.
-include $(BUILD)/media_src_gen.mk
MEDIA_REGEN := $(if $(strip $(filter-out $(MEDIA_SRC),$(MEDIA_SRC_GEN)) $(filter-out $(MEDIA_SRC_GEN),$(MEDIA_SRC))),media-regen)
media-regen:
.PHONY: media-regen
.SECONDARY: $(MEDIA_GEN_C)

$(BUILD)/media/%.c: lib/pbio/src/image/media/%.bmp $(MEDIA_CONVERT)
	$(ECHO) "GEN $@"
	$(Q)mkdir -p $(dir $@)
	$(Q)$(PYTHON) $(MEDIA_CONVERT) -o $@ $<

$(BUILD)/media/%.c: lib/pbio/src/image/media/%.jpg $(MEDIA_CONVERT)
	$(ECHO) "GEN $@"
	$(Q)mkdir -p $(dir $@)
	$(Q)$(PYTHON) $(MEDIA_CONVERT) -o $@ $<

$(BUILD)/media/%.c: lib/pbio/src/image/media/%.png $(MEDIA_CONVERT)
	$(ECHO) "GEN $@"
	$(Q)mkdir -p $(dir $@)
	$(Q)$(PYTHON) $(MEDIA_CONVERT) -o $@ $<

$(BUILD)/media/%.c: lib/pbio/src/image/media/%.svg $(MEDIA_CONVERT)
	$(ECHO) "GEN $@"
	$(Q)mkdir -p $(dir $@)
	$(Q)$(PYTHON) $(MEDIA_CONVERT) -o $@ $<

$(BUILD)/pbio_image_media.h $(BUILD)/pb_type_image_attributes.c &: $(MEDIA_CONVERT) $(MEDIA_REGEN)
	$(ECHO) "Generating image media files"
	$(Q)mkdir -p $(BUILD)
	$(Q)$(PYTHON) $(MEDIA_CONVERT) --decls $(BUILD)/pbio_image_media.h --attrs $(BUILD)/pb_type_image_attributes.c $(MEDIA_SRC)
	$(ECHO) "MEDIA_SRC_GEN = $(MEDIA_SRC)" > $(BUILD)/media_src_gen.mk

$(BUILD)/font_liberationsans_regular_14.c: $(PBTOP)/lib/pbio/src/image/fonts/LiberationSans-Regular.ttf $(FONT_CONVERT)
	$(ECHO) "GEN $@"
	$(Q)$(PYTHON) $(FONT_CONVERT) $< 14 > $@

$(BUILD)/font_terminus_normal_16.c: $(PBTOP)/lib/pbio/src/image/fonts/terminus-normal.otb $(FONT_CONVERT)
	$(ECHO) "GEN $@"
	$(Q)$(PYTHON) $(FONT_CONVERT) $< 16 > $@

$(BUILD)/font_mono_8x5_8.c: $(PBTOP)/lib/pbio/src/image/fonts/mono_8x5.png $(FONT_CONVERT)
	$(ECHO) "GEN $@"
	$(Q)$(PYTHON) $(FONT_CONVERT) --image $< 8 > $@

$(BUILD)/hmi_lcd_ui_credits.c: $(CREDITS_CONVERT)
	$(ECHO) "Generating credits file"
	$(Q)$(PYTHON) $(CREDITS_CONVERT) $(BUILD)

$(BUILD)/firmware.elf $(BUILD)/pybricks-virtualhub: $(LD_FILES) $(OBJ)
	$(ECHO) "LINK $@"
	$(Q)$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJ) $(LIBS)
	$(Q)$(SIZE) -A $@

$(BUILD)/firmware.stripped.elf: $(BUILD)/firmware.elf
	$(ECHO) "STRIP $@"
	$(Q)$(STRIP) $< -o $@

# firmware blob without checksum
$(BUILD)/firmware-obj.bin: $(BUILD)/firmware.elf
	$(ECHO) "BIN creating firmware base file"
	$(Q)$(OBJCOPY) -O binary $(FW_SECTIONS) $^ $@
	$(ECHO) "`wc -c < $@` bytes"

ifeq ($(PB_MCU_FAMILY),TIAM1808)

MAKE_BOOTABLE_IMAGE = $(PBTOP)/bricks/ev3/make_bootable_image.py

# For EV3, merge firmware blob with u-boot to create a bootable image.
$(BUILD)/firmware-base.bin: $(MAKE_BOOTABLE_IMAGE) $(PBTOP)/lib/pbio/platform/ev3/u-boot.bin $(BUILD)/firmware.stripped.elf $(EV3_EXTRA_FILES)
	$(Q)$(MAKE_BOOTABLE_IMAGE) $(PBTOP)/lib/pbio/platform/ev3/u-boot.bin $(BUILD)/firmware.stripped.elf $@ $(if $(EV3_EXTRA_FILES),--extra $(EV3_EXTRA_FILES))

# The hub name offset is scraped from the ELF embedded in the firmware image.
$(BUILD)/firmware.metadata.json: METADATA_ARGS = --elf $(BUILD)/firmware.stripped.elf
$(BUILD)/firmware.metadata.json: $(BUILD)/firmware.stripped.elf

else
# For embeded systems, the firmware is just the base file.
$(BUILD)/firmware-base.bin: $(BUILD)/firmware-obj.bin
# Safety requirement for SPIKE Prime
ifneq ($(findstring prime_hub,$(PBIO_PLATFORM)),)
	$(Q)od -An -t u1 -j 0x264 -N 1 $< | awk '{if ($$1 >= 15) { print "Error: byte at 0x264 must be < 0xf"; exit 1 } }'
ifeq ($(PBIO_PLATFORM),prime_hub_f4)
	$(Q)od -An -t u1 -j 0x1f0 -N 1 $< | awk '{if ($$1 >= 15) { print "Error: byte at 0x1f0 must be < 0xf"; exit 1 } }'
endif
endif
	$(Q)cp $< $@
endif

$(BUILD)/firmware.metadata.json: $(BUILD)/firmware.elf $(METADATA)
	$(ECHO) "META creating firmware metadata"
	$(Q)$(METADATA) $(FW_VERSION) $(PBIO_PLATFORM) $<.map $@ $(METADATA_ARGS)

# firmware.zip file
ZIP_FILES := \
	$(BUILD)/firmware-base.bin \
	$(BUILD)/firmware.metadata.json \
	ReadMe_OSS.txt \

$(BUILD)/firmware.zip: $(ZIP_FILES)
	$(ECHO) "ZIP creating firmware package"
	$(Q)$(ZIP) -j $@ $^

# PRU firmware
$(BUILD)/pru_suart.bin.o: $(PBTOP)/lib/pbio/drv/uart/uart_ev3_pru_lib/pru_suart.bin
	$(Q)$(OBJCOPY) -I binary -O elf32-littlearm -B arm \
		--rename-section .data=.pru0,alloc,load,readonly,data,contents $^ $@
$(BUILD)/pru_ledpwm.bin.o: $(PBTOP)/lib/pbio/platform/ev3/pru_ledpwm.bin
	$(Q)$(OBJCOPY) -I binary -O elf32-littlearm -B arm \
		--rename-section .data=.pru1,alloc,load,readonly,data,contents $^ $@

# Name given to the hub being flashed. Also picks which hub to flash when
# several are attached, since a hub running Pybricks carries its name in its
# USB product string. A hub already in its bootloader does not, so it is
# flashed whatever it used to be called.
NAME ?= $(PBIO_PLATFORM)

deploy: $(BUILD)/firmware.zip
	$(Q)$(FLASH) $< --name $(NAME)

.DELETE_ON_ERROR:

include $(TOP)/py/mkrules.mk

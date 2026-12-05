#
# SPDX-License-Identifier: BSD-3-Clause
#

# Allwinner A733 supports Armv8.2 extensions
ARM_ARCH_MAJOR := 8
ARM_ARCH_MINOR := 2

# There are 8 cores in 1 cluster
PLATFORM_MAX_CPUS_PER_CLUSTER := 8

# A733 has new style of watchdog core
SUNXI_STANDALONE_WATCHDOG := 1

# The differences between the platforms are covered by the include files.
include plat/allwinner/common/allwinner-common.mk
include plat/allwinner/common/allwinner-common-a55.mk
include plat/allwinner/common/allwinner-common-a76.mk

# Put NOBITS memory in the first 64K of SRAM A2, overwriting U-Boot's SPL.
SEPARATE_NOBITS_REGION	:=	1

BL31_SOURCES		+=	common/fdt_wrappers.c			\
				drivers/mentor/i2c/mi2cv.c

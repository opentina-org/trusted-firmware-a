/*
 * Copyright (c) 2017-2021, ARM Limited and Contributors. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <arch_helpers.h>
#include <common/debug.h>
#include <drivers/delay_timer.h>
#include <lib/mmio.h>
#include <lib/psci/psci.h>

#include <sunxi_gic.h>
#include <sunxi_mmap.h>
#include <sunxi_private.h>

#define SUNXI_WDOG0_CTRL_REG		(SUNXI_R_WDOG_BASE + 0x0010)
#define SUNXI_WDOG0_CFG_REG		(SUNXI_R_WDOG_BASE + 0x0014)
#define SUNXI_WDOG0_MODE_REG		(SUNXI_R_WDOG_BASE + 0x0018)

/*
 * Standalone watchdog peripheral (allwinner,wdt-v103 on A523/A733) resides at
 * SUNXI_WDOG_BASE (0x02050000) rather than SUNXI_R_WDOG_BASE and supports
 * keyed whole-system soft reset via WDT_SRST_REG.
 */
#define SUNXI_WDOG_SRST_REG		(SUNXI_WDOG_BASE + 0x0008)
#define SUNXI_WDOG_CFG_V103_REG		(SUNXI_WDOG_BASE + 0x0010)
#define SUNXI_WDOG_OUT_CFG_REG		(SUNXI_WDOG_BASE + 0x0018)

static int sunxi_pwr_domain_on(u_register_t mpidr)
{
	sunxi_cpu_on(mpidr);

	return PSCI_E_SUCCESS;
}

static void sunxi_pwr_domain_off(const psci_power_state_t *target_state)
{
	sunxi_gic_cpu_disable();

	sunxi_cpu_power_off_self();
}

static void sunxi_pwr_domain_on_finish(const psci_power_state_t *target_state)
{
	sunxi_gic_cpu_enable();
}

static void __dead2 sunxi_system_off(void)
{
	sunxi_gic_cpu_disable();

	/* Attempt to power down the board (may not return) */
	sunxi_power_down();

	/* Turn off all CPUs */
	sunxi_cpu_power_off_others();
	sunxi_cpu_power_off_self();
	psci_power_down_wfi();
}

#pragma weak sunxi_power_reset
void sunxi_power_reset(void)
{
}

static void __dead2 sunxi_system_reset(void)
{
	sunxi_gic_cpu_disable();

	/* Attempt a full PMIC power-cycle reset first (may not return) */
	sunxi_power_reset();

#if SUNXI_STANDALONE_WATCHDOG
	/* Configure whole-system reset output and trigger soft reset */
	mmio_write_32(SUNXI_WDOG_CFG_V103_REG, 0x16aa0001);
	mmio_write_32(SUNXI_WDOG_OUT_CFG_REG, 0x16aa0002);
	dsb();
	mmio_write_32(SUNXI_WDOG_SRST_REG, 0x16aa0001);
	dsb();
	mdelay(1000);
#else
	/* Reset the whole system when the watchdog times out */
	mmio_write_32(SUNXI_WDOG0_CFG_REG, 1);
	/* Enable the watchdog with the shortest timeout (0.5 seconds) */
	mmio_write_32(SUNXI_WDOG0_MODE_REG, (0 << 4) | 1);
	/* Wait for twice the watchdog timeout before panicking */
	mdelay(1000);
#endif

	ERROR("PSCI: System reset failed\n");
	panic();
}

static const plat_psci_ops_t sunxi_native_psci_ops = {
	.pwr_domain_on			= sunxi_pwr_domain_on,
	.pwr_domain_off			= sunxi_pwr_domain_off,
	.pwr_domain_on_finish		= sunxi_pwr_domain_on_finish,
	.system_off			= sunxi_system_off,
	.system_reset			= sunxi_system_reset,
	.validate_ns_entrypoint		= sunxi_validate_ns_entrypoint,
};

void sunxi_set_native_psci_ops(const plat_psci_ops_t **psci_ops)
{
	*psci_ops = &sunxi_native_psci_ops;
}

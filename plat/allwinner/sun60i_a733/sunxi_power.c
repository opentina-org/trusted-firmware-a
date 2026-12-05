/*
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <errno.h>

#include <arch_helpers.h>
#include <common/debug.h>
#include <common/fdt_wrappers.h>
#include <drivers/delay_timer.h>
#include <drivers/mentor/mi2cv.h>
#include <lib/mmio.h>
#include <libfdt.h>
#include <platform_def.h>

#include <sunxi_cpucfg.h>
#include <sunxi_def.h>
#include <sunxi_mmap.h>
#include <sunxi_private.h>

/* AXP318W (Tina AXP8191) registers on s_i2c0 (0x07083000) */
#define AXP318W_ON_INDICATE_REG		0x00
#define AXP318W_DATA_BUFFER0_REG	0x04
#define AXP318W_PWR_DISABLE_DOWN_REG	0x55
#define AXP318W_SOFT_RESTART_BIT	BIT(6)
#define AXP318W_SOFT_POWEROFF_BIT	BIT(7)

/* Allwinner TWI Line Control Register (+0x20) for SDA stuck-low recovery */
#define SUNXI_TWI_LCR_REG		(SUNXI_R_I2C_BASE + 0x20)
#define SUNXI_TWI_LCR_SCL_EN		BIT(2)
#define SUNXI_TWI_LCR_SCL_HIGH		BIT(3)
#define SUNXI_TWI_LCR_SDA_STATE		BIT(4)

static enum pmic_type {
	PMIC_UNKNOWN,
	PMIC_AXP318W,
} pmic;

static uint8_t pmic_bus_addr;

static void sunxi_r_twi_recover_bus(void)
{
	uint32_t lcr = mmio_read_32(SUNXI_TWI_LCR_REG);

	if ((lcr & SUNXI_TWI_LCR_SDA_STATE) != 0U) {
		return;
	}

	mmio_setbits_32(SUNXI_TWI_LCR_REG, SUNXI_TWI_LCR_SCL_EN);
	for (unsigned int i = 0; i < 9U; i++) {
		if ((mmio_read_32(SUNXI_TWI_LCR_REG) &
		     SUNXI_TWI_LCR_SDA_STATE) != 0U) {
			break;
		}
		mmio_clrbits_32(SUNXI_TWI_LCR_REG, SUNXI_TWI_LCR_SCL_HIGH);
		udelay(10);
		mmio_setbits_32(SUNXI_TWI_LCR_REG, SUNXI_TWI_LCR_SCL_HIGH);
		udelay(10);
	}
	mmio_clrbits_32(SUNXI_TWI_LCR_REG, SUNXI_TWI_LCR_SCL_EN);
}

static int pmic_bus_init(uint16_t socid)
{
	int ret;

	ret = sunxi_init_platform_r_twi(socid, false);
	if (ret != 0) {
		return ret;
	}

	sunxi_r_twi_recover_bus();
	i2c_init((void *)SUNXI_R_I2C_BASE);

	return 0;
}

static int axp318w_read(uint8_t reg)
{
	uint8_t val = 0;
	int ret;

	ret = i2c_write(pmic_bus_addr, 0, 0, &reg, 1);
	if (ret == 0) {
		ret = i2c_read(pmic_bus_addr, 0, 0, &val, 1);
	}
	if (ret != 0) {
		ERROR("PMIC: Cannot read register 0x%02x: %d\n", reg, ret);
		return ret;
	}

	return val;
}

static int axp318w_write(uint8_t reg, uint8_t val)
{
	int ret;

	ret = i2c_write(pmic_bus_addr, reg, 1, &val, 1);
	if (ret != 0) {
		ERROR("PMIC: Cannot write register 0x%02x: %d\n", reg, ret);
	}

	return ret;
}

static int axp318w_setbits(uint8_t reg, uint8_t set_mask)
{
	int val = axp318w_read(reg);

	if (val < 0) {
		return val;
	}

	return axp318w_write(reg, (uint8_t)val | set_mask);
}

int sunxi_pmic_setup(uint16_t socid, const void *fdt)
{
	uint32_t reg;
	int node;
	int ret;

	if (fdt == NULL) {
		return -ENOENT;
	}

	node = fdt_node_offset_by_compatible(fdt, 0, "x-powers,axp318w");
	if (node < 0) {
		INFO("PMIC: No AXP318W node in DT, skipping setup.\n");
		return -ENODEV;
	}

	if (fdt_read_uint32(fdt, node, "reg", &reg) != 0 || reg > 0x7fU) {
		ERROR("PMIC: Invalid or missing reg property on AXP318W node.\n");
		return -EINVAL;
	}

	pmic_bus_addr = (uint8_t)reg;
	ret = pmic_bus_init(socid);
	if (ret != 0) {
		ERROR("PMIC: Could not initialize R_I2C0: %d\n", ret);
		return ret;
	}

	if (axp318w_read(AXP318W_ON_INDICATE_REG) < 0) {
		return -EIO;
	}

	pmic = PMIC_AXP318W;
	NOTICE("BL31: PMIC: Detected AXP318W at 0x%02x\n", pmic_bus_addr);

	return 0;
}

void sunxi_power_reset(void)
{
	if (pmic != PMIC_AXP318W) {
		return;
	}

	if (pmic_bus_init(SUNXI_SOC_A733) != 0) {
		return;
	}

	/* Record reboot indicator in data buffer 0 and trigger full-rail PMIC reset */
	(void)axp318w_write(AXP318W_DATA_BUFFER0_REG, 0x01);
	if (axp318w_setbits(AXP318W_PWR_DISABLE_DOWN_REG,
			    AXP318W_SOFT_RESTART_BIT) == 0) {
		dsb();
		mdelay(500);
	}
}

void sunxi_power_down(void)
{
	if (pmic != PMIC_AXP318W) {
		return;
	}

	if (pmic_bus_init(SUNXI_SOC_A733) != 0) {
		return;
	}

	(void)axp318w_write(AXP318W_DATA_BUFFER0_REG, 0x00);
	if (axp318w_setbits(AXP318W_PWR_DISABLE_DOWN_REG,
			    AXP318W_SOFT_POWEROFF_BIT) == 0) {
		dsb();
		mdelay(500);
	}
}

void sunxi_cpu_power_off_self(void)
{
	sunxi_cpu_off(read_mpidr());
}

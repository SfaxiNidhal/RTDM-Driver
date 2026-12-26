/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Accès direct aux registres GPIO BCM2711 / BCM2837.
 * En contexte temps réel, on ne doit pas appeler gpio_direction_*() :
 * sur Raspberry Pi ce chemin passe par pinctrl, qui prend un mutex Linux.
 */
#ifndef BCM_GPIO_H
#define BCM_GPIO_H

#include <linux/io.h>

#define BCM_GPFSEL0 0x00
#define BCM_GPSET0  0x1c
#define BCM_GPCLR0  0x28
#define BCM_GPLEV0  0x34

/* Pi 4 : 0xfe200000 (défaut). Pi 3 : insmod ... gpio_base=0x3f200000 */
static unsigned long gpio_base = 0xfe200000UL;
module_param(gpio_base, ulong, 0444);
MODULE_PARM_DESC(gpio_base, "Adresse physique des registres GPIO");

static void __iomem *gpio_regs;

/* Lecture-modification-écriture : appelant responsable du verrou. */
static inline void bcm_set_direction(unsigned int pin, int output)
{
	void __iomem *reg = gpio_regs + BCM_GPFSEL0 + (pin / 10) * 4;
	unsigned int shift = (pin % 10) * 3;
	u32 v = readl(reg);

	v &= ~(7u << shift);
	if (output)
		v |= 1u << shift;
	writel(v, reg);
}

static inline void bcm_write(unsigned int pin, int value)
{
	writel(1u << pin, gpio_regs + (value ? BCM_GPSET0 : BCM_GPCLR0));
}

static inline int bcm_read(unsigned int pin)
{
	return !!(readl(gpio_regs + BCM_GPLEV0) & (1u << pin));
}

#endif

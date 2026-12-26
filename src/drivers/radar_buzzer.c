// SPDX-License-Identifier: GPL-2.0
/*
 * Pilote RTDM d'un buzzer. Une tâche temps réel noyau génère le rythme.
 * write() : '0' silence, '1' lent, '2' rapide, '3' danger.
 * read()  : mode courant (un caractère).
 */
#include <linux/module.h>
#include <linux/gpio.h>
#include <rtdm/driver.h>
#include "../include/bcm_gpio.h"
#include "../include/radar_common.h"
#include "../include/radar_logic.h"

#define BUZZER_PRIO 30

static unsigned int gpio_buzzer = 5;
module_param(gpio_buzzer, uint, 0444);

static rtdm_task_t beep_task;
static rtdm_event_t mode_changed;
static unsigned int mode;	/* enum radar_zone ; écriture atomique d'un mot */

static void beep(void *arg)
{
	int level = 0;

	while (!rtdm_task_should_stop()) {
		unsigned int half = radar_half_period_ms(mode);
		int ret;

		if (!half)
			level = 0;
		else
			level = !level;
		bcm_write(gpio_buzzer, level);

		/* 0 = attente infinie : en silence, la tâche ne consomme rien. */
		ret = rtdm_event_timedwait(&mode_changed,
					   (nanosecs_rel_t)half * 1000000, NULL);
		if (ret && ret != -ETIMEDOUT)
			break;
	}
	bcm_write(gpio_buzzer, 0);
}

static void buzzer_set(unsigned int new_mode)
{
	if (new_mode == mode)
		return;	/* ne pas réinitialiser le rythme à chaque mesure */
	mode = new_mode;
	rtdm_event_signal(&mode_changed);
}

static ssize_t buzzer_write_rt(struct rtdm_fd *fd, const void __user *buf, size_t len)
{
	char c;
	int ret;

	if (len < 1)
		return -EINVAL;
	ret = rtdm_safe_copy_from_user(fd, &c, buf, 1);	/* taille fixe : pas de débordement */
	if (ret)
		return ret;
	if (c < '0' || c > '3')
		return -EINVAL;
	buzzer_set(c - '0');
	return len;
}

static ssize_t buzzer_read_rt(struct rtdm_fd *fd, void __user *buf, size_t len)
{
	char c = '0' + mode;
	int ret;

	if (len < 1)
		return -EINVAL;
	ret = rtdm_safe_copy_to_user(fd, buf, &c, 1);
	return ret ? ret : 1;
}

static int buzzer_open(struct rtdm_fd *fd, int oflags) { return 0; }

/* Si l'application se termine ou plante, le buzzer se tait. */
static void buzzer_close(struct rtdm_fd *fd)
{
	buzzer_set(ZONE_LIBRE);
}

static struct rtdm_driver buzzer_driver = {
	.profile_info = RTDM_PROFILE_INFO(radar_buzzer, RTDM_CLASS_EXPERIMENTAL, 2, 1),
	.device_flags = RTDM_NAMED_DEVICE | RTDM_EXCLUSIVE,
	.device_count = 1,
	.ops = {
		.open     = buzzer_open,
		.close    = buzzer_close,
		.read_rt  = buzzer_read_rt,
		.write_rt = buzzer_write_rt,
	},
};

static struct rtdm_device buzzer_device = {
	.driver = &buzzer_driver,
	.label  = RADAR_BUZZER_LABEL,
};

static int __init buzzer_init(void)
{
	int ret;

	if (gpio_buzzer > 27)
		return -EINVAL;

	ret = gpio_request(gpio_buzzer, "radar_buzzer");
	if (ret)
		return ret;
	ret = gpio_direction_output(gpio_buzzer, 0);
	if (ret)
		goto err_gpio;

	gpio_regs = ioremap(gpio_base, 0x100);
	if (!gpio_regs) {
		ret = -ENOMEM;
		goto err_gpio;
	}

	rtdm_event_init(&mode_changed, 0);
	ret = rtdm_task_init(&beep_task, "radar_beep", beep, NULL, BUZZER_PRIO, 0);
	if (ret)
		goto err_event;

	ret = rtdm_dev_register(&buzzer_device);
	if (ret)
		goto err_task;
	return 0;

err_task:
	rtdm_task_destroy(&beep_task);
err_event:
	rtdm_event_destroy(&mode_changed);
	iounmap(gpio_regs);
err_gpio:
	gpio_free(gpio_buzzer);
	return ret;
}

static void __exit buzzer_exit(void)
{
	rtdm_dev_unregister(&buzzer_device);
	rtdm_task_destroy(&beep_task);	/* arrêter la tâche AVANT de libérer le GPIO */
	bcm_write(gpio_buzzer, 0);
	rtdm_event_destroy(&mode_changed);
	iounmap(gpio_regs);
	gpio_free(gpio_buzzer);
}

module_init(buzzer_init);
module_exit(buzzer_exit);
MODULE_LICENSE("GPL");
MODULE_AUTHOR("Nidhal SFAXI");
MODULE_DESCRIPTION("Pilote RTDM pour buzzer");

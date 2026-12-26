// SPDX-License-Identifier: GPL-2.0
/*
 * Pilote RTDM d'un télémètre ultrason à un seul fil (Grove Ultrasonic Ranger).
 *
 * read() (mode primaire) : impulsion de 10 us, puis le thread DORT pendant que
 * l'interruption temps réel horodate les deux fronts de l'écho.
 */
#include <linux/module.h>
#include <linux/gpio.h>
#include <linux/irq.h>
#include <rtdm/driver.h>
#include "../include/bcm_gpio.h"
#include "../include/radar_common.h"
#include "../include/radar_logic.h"

#define ECHO_TIMEOUT_NS  (30 * 1000 * 1000LL)	/* ~5 m */
#define MIN_INTERVAL_NS  (60 * 1000 * 1000LL)	/* laisse mourir l'écho précédent */

static unsigned int gpio_sig = 16;
module_param(gpio_sig, uint, 0444);

enum state { IDLE, WAIT_RISE, WAIT_FALL };

static struct {
	rtdm_irq_t irq;
	rtdm_event_t echo_done;
	rtdm_mutex_t busy;	/* un seul lecteur à la fois */
	rtdm_lock_t lock;	/* partagé avec l'interruption */
	enum state state;
	nanosecs_abs_t rise, fall, last_trigger;
} sonar;

static int sonar_isr(rtdm_irq_t *handle)
{
	nanosecs_abs_t now = rtdm_clock_read_monotonic();
	int level = bcm_read(gpio_sig);

	rtdm_lock_get(&sonar.lock);
	if (sonar.state == WAIT_RISE && level) {
		sonar.rise = now;
		sonar.state = WAIT_FALL;
	} else if (sonar.state == WAIT_FALL && !level) {
		sonar.fall = now;
		sonar.state = IDLE;
		rtdm_event_signal(&sonar.echo_done);
	}
	rtdm_lock_put(&sonar.lock);
	return RTDM_IRQ_HANDLED;
}

static void sonar_trigger(void)
{
	rtdm_lockctx_t ctx;

	rtdm_lock_get_irqsave(&sonar.lock, ctx);
	sonar.state = IDLE;
	bcm_set_direction(gpio_sig, 1);
	bcm_write(gpio_sig, 0);
	rtdm_lock_put_irqrestore(&sonar.lock, ctx);

	rtdm_task_busy_sleep(2000);
	bcm_write(gpio_sig, 1);
	rtdm_task_busy_sleep(10000);
	bcm_write(gpio_sig, 0);

	rtdm_lock_get_irqsave(&sonar.lock, ctx);
	bcm_set_direction(gpio_sig, 0);
	rtdm_event_clear(&sonar.echo_done);
	sonar.state = WAIT_RISE;
	rtdm_lock_put_irqrestore(&sonar.lock, ctx);
}

static ssize_t sonar_read_rt(struct rtdm_fd *fd, void __user *buf, size_t len)
{
	struct radar_measure m;
	nanosecs_rel_t since;
	rtdm_lockctx_t ctx;
	int ret;

	if (len < sizeof(m))
		return -EINVAL;

	ret = rtdm_mutex_lock(&sonar.busy);
	if (ret)
		return ret;

	since = rtdm_clock_read_monotonic() - sonar.last_trigger;
	if (since < MIN_INTERVAL_NS) {
		ret = rtdm_task_sleep(MIN_INTERVAL_NS - since);
		if (ret)
			goto out;
	}

	sonar.last_trigger = rtdm_clock_read_monotonic();
	sonar_trigger();

	ret = rtdm_event_timedwait(&sonar.echo_done, ECHO_TIMEOUT_NS, NULL);
	if (ret) {
		rtdm_lock_get_irqsave(&sonar.lock, ctx);
		sonar.state = IDLE;
		rtdm_lock_put_irqrestore(&sonar.lock, ctx);
		goto out;	/* -ETIMEDOUT : aucun écho */
	}

	m.timestamp_ns = sonar.rise;
	m.echo_us = (u32)rtdm_udiv64(sonar.fall - sonar.rise, 1000);
	m.distance_mm = radar_echo_to_mm(m.echo_us);
	ret = rtdm_safe_copy_to_user(fd, buf, &m, sizeof(m));
out:
	rtdm_mutex_unlock(&sonar.busy);
	return ret ? ret : (ssize_t)sizeof(m);
}

static int sonar_open(struct rtdm_fd *fd, int oflags) { return 0; }
static void sonar_close(struct rtdm_fd *fd) { }

static struct rtdm_driver sonar_driver = {
	.profile_info = RTDM_PROFILE_INFO(radar_sonar, RTDM_CLASS_EXPERIMENTAL, 1, 1),
	.device_flags = RTDM_NAMED_DEVICE,
	.device_count = 1,
	.ops = {
		.open    = sonar_open,
		.close   = sonar_close,
		.read_rt = sonar_read_rt,
	},
};

static struct rtdm_device sonar_device = {
	.driver = &sonar_driver,
	.label  = RADAR_SONAR_LABEL,
};

static int __init sonar_init(void)
{
	int irq, ret;

	if (gpio_sig > 27)
		return -EINVAL;

	ret = gpio_request(gpio_sig, "radar_sonar");
	if (ret)
		return ret;
	ret = gpio_direction_input(gpio_sig);
	if (ret)
		goto err_gpio;

	gpio_regs = ioremap(gpio_base, 0x100);
	if (!gpio_regs) {
		ret = -ENOMEM;
		goto err_gpio;
	}

	rtdm_lock_init(&sonar.lock);
	rtdm_mutex_init(&sonar.busy);
	rtdm_event_init(&sonar.echo_done, 0);

	irq = gpio_to_irq(gpio_sig);
	if (irq < 0) {
		ret = irq;
		goto err_sync;
	}
	irq_set_irq_type(irq, IRQ_TYPE_EDGE_BOTH);
	ret = rtdm_irq_request(&sonar.irq, irq, sonar_isr, 0, "radar_sonar", NULL);
	if (ret)
		goto err_sync;

	ret = rtdm_dev_register(&sonar_device);
	if (ret)
		goto err_irq;
	return 0;

err_irq:
	rtdm_irq_free(&sonar.irq);
err_sync:
	rtdm_event_destroy(&sonar.echo_done);
	rtdm_mutex_destroy(&sonar.busy);
	iounmap(gpio_regs);
err_gpio:
	gpio_free(gpio_sig);
	return ret;
}

static void __exit sonar_exit(void)
{
	rtdm_dev_unregister(&sonar_device);
	rtdm_irq_free(&sonar.irq);
	rtdm_event_destroy(&sonar.echo_done);
	rtdm_mutex_destroy(&sonar.busy);
	iounmap(gpio_regs);
	gpio_free(gpio_sig);
}

module_init(sonar_init);
module_exit(sonar_exit);
MODULE_LICENSE("GPL");
MODULE_AUTHOR("Nidhal SFAXI");
MODULE_DESCRIPTION("Pilote RTDM pour telemetre ultrason un fil");

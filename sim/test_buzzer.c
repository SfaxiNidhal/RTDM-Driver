/* Exécute la tâche du buzzer en temps virtuel avec un scénario d'écritures. */
#include "../src/drivers/radar_buzzer.c"

static int step, toggles[4], prev_level;
static struct rtdm_fd fd;

static void on_write(unsigned int off, uint32_t v)
{
	int level = off == BCM_GPSET0;

	if ((off == BCM_GPSET0 || off == BCM_GPCLR0) && level != prev_level) {
		if (level)
			toggles[mode]++;
		prev_level = level;
	}
}

static void send(char c)
{
	assert(buzzer_driver.ops.write_rt(&fd, &c, 1) == 1);
}

static int rtdm_event_timedwait(rtdm_event_t *e, nanosecs_rel_t timeout, void *seq)
{
	static nanosecs_abs_t phase_start;
	static const char script[] = "1230";

	if (!e->pending && timeout && sim_now - phase_start < 2000000000ULL) {
		sim_now += timeout;
		return -ETIMEDOUT;
	}
	if (e->pending) {
		e->pending = 0;
		return 0;
	}
	if (step < 4) {
		if (!timeout)
			puts("[OK] silence : la tâche dort (attente infinie, 0 % CPU)");
		phase_start = sim_now;
		send(script[step++]);
		e->pending = 0;
		return 0;
	}
	sim_stop = 1;
	return -EIDRM;
}

int main(void)
{
	char c = '7';
	int i;

	assert(sim_module_init() == 0);
	sim_on_write = on_write;
	sim_task_proc(NULL);
	for (i = 1; i <= 3; i++)
		printf("[OK] mode %d : %2d bips en 2 s (demi-période %u ms)\n",
		       i, toggles[i], radar_half_period_ms(i));
	assert(toggles[1] >= 2 && toggles[1] <= 3 && toggles[2] >= 5 && toggles[2] <= 6);
	assert(toggles[3] >= 20 && toggles[3] <= 21 && !prev_level);
	assert(buzzer_driver.ops.write_rt(&fd, &c, 1) == -EINVAL);
	puts("[OK] commande invalide refusée (-EINVAL)");
	mode = 3;
	buzzer_driver.ops.close(&fd);
	assert(mode == 0);
	puts("[OK] fermeture du périphérique -> buzzer coupé");
	sim_module_exit();
	return 0;
}

/* Simule le capteur : à l'attente de l'écho, on produit les deux fronts. */
#include "../src/drivers/radar_sonar.c"

static unsigned int fake_echo_us;	/* 0 = capteur débranché */

static int rtdm_event_timedwait(rtdm_event_t *e, nanosecs_rel_t timeout, void *seq)
{
	if (!fake_echo_us) {
		sim_now += timeout;
		return -ETIMEDOUT;
	}
	sim_now += 750000;			/* temps de réaction du capteur */
	sim_reg[BCM_GPLEV0 / 4] |= 1u << gpio_sig;
	sonar.irq.handler(&sonar.irq);
	sim_now += fake_echo_us * 1000ULL;
	sim_reg[BCM_GPLEV0 / 4] &= ~(1u << gpio_sig);
	sonar.irq.handler(&sonar.irq);
	assert(e->pending);
	e->pending = 0;
	return 0;
}

int main(void)
{
	static const unsigned int cm[] = { 120, 55, 30, 10 };
	struct radar_measure m;
	struct rtdm_fd fd;
	unsigned int i;

	assert(sim_module_init() == 0);
	for (i = 0; i < 4; i++) {
		fake_echo_us = cm[i] * 20000 / 343 + 1;
		assert(sonar_driver.ops.read_rt(&fd, &m, sizeof(m)) == sizeof(m));
		printf("[OK] obstacle %3u cm -> echo %5u us, mesure %4u mm, zone %d\n",
		       cm[i], m.echo_us, m.distance_mm, radar_zone_from_mm(m.distance_mm));
		assert(m.echo_us == fake_echo_us);
		assert(m.distance_mm + 2 >= cm[i] * 10 && m.distance_mm <= cm[i] * 10 + 2);
	}
	fake_echo_us = 0;
	assert(sonar_driver.ops.read_rt(&fd, &m, sizeof(m)) == -ETIMEDOUT);
	puts("[OK] capteur absent -> -ETIMEDOUT (aucune boucle bloquante)");
	assert(sonar_driver.ops.read_rt(&fd, &m, 2) == -EINVAL);
	puts("[OK] tampon trop petit -> -EINVAL");
	sim_module_exit();
	return 0;
}

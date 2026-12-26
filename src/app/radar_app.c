// SPDX-License-Identifier: GPL-2.0
/*
 * Application radar de recul (skin POSIX de Xenomai).
 *  - thread temps réel : capteur -> buzzer, toutes les 100 ms ;
 *  - thread principal (non temps réel) : terminal et écran LCD I2C.
 * Les deux communiquent par une file de messages non bloquante côté temps réel.
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <mqueue.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include "../include/radar_common.h"
#include "../include/radar_logic.h"

#define PERIOD_NS   100000000L
#define QUEUE_NAME  "/radar_q"
#define LCD_ADDR    0x3e

struct report {
	int stop, error;
	unsigned int mm, zone;
	long jitter_us;		/* retard du réveil par rapport à l'échéance */
};

static volatile sig_atomic_t stop;
static int sonar_fd, buzzer_fd;

static void on_signal(int sig) { (void)sig; stop = 1; }

static void *rt_loop(void *arg)
{
	mqd_t q = *(mqd_t *)arg;
	struct timespec next, now;
	struct report r = { 0 };

	clock_gettime(CLOCK_MONOTONIC, &next);
	while (!stop) {
		struct radar_measure m;
		ssize_t n;
		char cmd;

		next.tv_nsec += PERIOD_NS;
		if (next.tv_nsec >= 1000000000L) {
			next.tv_nsec -= 1000000000L;
			next.tv_sec++;
		}
		clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
		clock_gettime(CLOCK_MONOTONIC, &now);
		r.jitter_us = (now.tv_sec - next.tv_sec) * 1000000L +
			      (now.tv_nsec - next.tv_nsec) / 1000;

		n = read(sonar_fd, &m, sizeof(m));
		if (n == (ssize_t)sizeof(m)) {
			r.error = 0;
			r.mm = m.distance_mm;
			r.zone = radar_zone_from_mm(m.distance_mm);
		} else {
			/* Une panne capteur n'est pas un obstacle : silence + message. */
			r.error = n < 0 ? errno : EIO;
			r.zone = ZONE_LIBRE;
		}
		cmd = '0' + r.zone;
		if (write(buzzer_fd, &cmd, 1) != 1)
			r.error = errno;
		mq_send(q, (const char *)&r, sizeof(r), 0);	/* file pleine : ignoré */
	}

	r.stop = 1;
	while (mq_send(q, (const char *)&r, sizeof(r), 0) && errno == EAGAIN) {
		struct timespec ms = { 0, 1000000 };
		nanosleep(&ms, NULL);
	}
	return NULL;
}

/* ---------- LCD (thread non temps réel) ---------- */
static void lcd_write(int fd, unsigned char ctrl, unsigned char v)
{
	unsigned char b[2] = { ctrl, v };

	if (fd >= 0 && write(fd, b, 2) != 2)
		perror("LCD");
}

static void lcd_cmd(int fd, unsigned char c)
{
	lcd_write(fd, 0x80, c);
	usleep(c <= 0x02 ? 2000 : 50);
}

/* Rétroéclairage des modules Grove RGB à l'adresse 0x62 ; ignoré s'il n'existe pas. */
static void lcd_backlight(int fd)
{
	static const unsigned char regs[][2] = {
		{ 0x00, 0x00 }, { 0x01, 0x00 }, { 0x08, 0xaa },
		{ 0x04, 0x20 }, { 0x03, 0x80 }, { 0x02, 0x80 },
	};
	unsigned int i;

	if (ioctl(fd, I2C_SLAVE, 0x62) == 0)
		for (i = 0; i < sizeof(regs) / sizeof(regs[0]); i++)
			if (write(fd, regs[i], 2) != 2)
				break;
	if (ioctl(fd, I2C_SLAVE, LCD_ADDR) < 0)
		perror("I2C_SLAVE");
}

static int lcd_open(void)
{
	int fd = open("/dev/i2c-1", O_RDWR);

	if (fd < 0 || ioctl(fd, I2C_SLAVE, LCD_ADDR) < 0) {
		fprintf(stderr, "LCD absent : affichage terminal seulement\n");
		if (fd >= 0)
			close(fd);
		return -1;
	}
	lcd_backlight(fd);
	usleep(50000);
	lcd_cmd(fd, 0x28);	/* 2 lignes */
	lcd_cmd(fd, 0x0c);	/* écran allumé, sans curseur */
	lcd_cmd(fd, 0x01);	/* effacer */
	lcd_cmd(fd, 0x06);	/* incrément du curseur */
	return fd;
}

static void lcd_line(int fd, int row, const char *s)
{
	char pad[17];
	int i;

	snprintf(pad, sizeof(pad), "%-16s", s);
	lcd_cmd(fd, row ? 0xc0 : 0x80);
	for (i = 0; i < 16; i++)
		lcd_write(fd, 0x40, pad[i]);
}

int main(void)
{
	static const char *names[] = { "LIBRE", "LOIN", "PROCHE", "DANGER !" };
	struct mq_attr attr = { .mq_maxmsg = 8, .mq_msgsize = sizeof(struct report) };
	struct sched_param prio = { .sched_priority = 70 };
	mqd_t tx, rx;
	pthread_attr_t ta;
	pthread_t th;
	struct report r;
	long worst = 0;
	int lcd, err;

	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);
	if (mlockall(MCL_CURRENT | MCL_FUTURE))
		perror("mlockall");

	sonar_fd = open(RADAR_SONAR_DEV, O_RDWR);
	if (sonar_fd < 0) {
		perror(RADAR_SONAR_DEV);
		return EXIT_FAILURE;
	}
	buzzer_fd = open(RADAR_BUZZER_DEV, O_RDWR);
	if (buzzer_fd < 0) {
		perror(RADAR_BUZZER_DEV);
		return EXIT_FAILURE;
	}

	mq_unlink(QUEUE_NAME);
	rx = mq_open(QUEUE_NAME, O_CREAT | O_RDONLY, 0600, &attr);
	tx = mq_open(QUEUE_NAME, O_WRONLY | O_NONBLOCK);
	if (rx == (mqd_t)-1 || tx == (mqd_t)-1) {
		perror("mq_open");
		return EXIT_FAILURE;
	}
	lcd = lcd_open();

	pthread_attr_init(&ta);
	pthread_attr_setinheritsched(&ta, PTHREAD_EXPLICIT_SCHED);
	pthread_attr_setschedpolicy(&ta, SCHED_FIFO);
	pthread_attr_setschedparam(&ta, &prio);
	err = pthread_create(&th, &ta, rt_loop, &tx);
	if (err) {
		fprintf(stderr, "thread temps réel : %s (sudo ?)\n", strerror(err));
		return EXIT_FAILURE;
	}

	for (;;) {
		char l1[32], l2[32];

		if (mq_receive(rx, (char *)&r, sizeof(r), NULL) < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		if (r.stop)
			break;
		if (r.jitter_us > worst)
			worst = r.jitter_us;
		if (r.error) {
			snprintf(l1, sizeof(l1), "ERREUR CAPTEUR");
			snprintf(l2, sizeof(l2), "code %d", r.error);
		} else {
			snprintf(l1, sizeof(l1), "Dist: %u.%u cm", r.mm / 10, r.mm % 10);
			snprintf(l2, sizeof(l2), "%s", names[r.zone]);
		}
		printf("%-18s %-10s gigue=%ld us (max %ld)\n", l1, l2, r.jitter_us, worst);
		fflush(stdout);
		if (lcd >= 0) {
			lcd_line(lcd, 0, l1);
			lcd_line(lcd, 1, l2);
		}
	}

	stop = 1;
	pthread_join(th, NULL);
	close(buzzer_fd);
	close(sonar_fd);
	mq_close(tx);
	mq_close(rx);
	mq_unlink(QUEUE_NAME);
	printf("Arrêt. Pire retard de réveil mesuré : %ld us\n", worst);
	return EXIT_SUCCESS;
}

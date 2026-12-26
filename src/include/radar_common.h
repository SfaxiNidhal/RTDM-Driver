/* SPDX-License-Identifier: GPL-2.0 */
/* Définitions partagées entre les pilotes (noyau) et l'application (utilisateur). */
#ifndef RADAR_COMMON_H
#define RADAR_COMMON_H

#include <linux/types.h>

/* Les périphériques RTDM nommés apparaissent sous /dev/rtdm/ (Xenomai 3). */
#define RADAR_SONAR_LABEL  "radar_sonar"
#define RADAR_BUZZER_LABEL "radar_buzzer"
#define RADAR_SONAR_DEV    "/dev/rtdm/" RADAR_SONAR_LABEL
#define RADAR_BUZZER_DEV   "/dev/rtdm/" RADAR_BUZZER_LABEL

/* Résultat d'une lecture du capteur. */
struct radar_measure {
	__u32 distance_mm;
	__u32 echo_us;
	__u64 timestamp_ns;	/* horloge monotone temps réel, au front montant */
};

#endif

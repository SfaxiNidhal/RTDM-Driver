/* SPDX-License-Identifier: GPL-2.0 */
/* Calculs purs, sans dépendance matérielle : testables sur un PC. */
#ifndef RADAR_LOGIC_H
#define RADAR_LOGIC_H

enum radar_zone { ZONE_LIBRE = 0, ZONE_LOIN = 1, ZONE_PROCHE = 2, ZONE_DANGER = 3 };

/* Aller-retour à 343 m/s : d[mm] = t[us] * 0,343 / 2 */
static inline unsigned int radar_echo_to_mm(unsigned int echo_us)
{
	return echo_us * 343u / 2000u;
}

static inline enum radar_zone radar_zone_from_mm(unsigned int mm)
{
	if (mm <= 150)
		return ZONE_DANGER;
	if (mm <= 400)
		return ZONE_PROCHE;
	if (mm < 700)
		return ZONE_LOIN;
	return ZONE_LIBRE;
}

/* Demi-période du bip en ms (0 = silence). */
static inline unsigned int radar_half_period_ms(enum radar_zone z)
{
	switch (z) {
	case ZONE_LOIN:   return 500;
	case ZONE_PROCHE: return 200;
	case ZONE_DANGER: return 50;
	default:          return 0;
	}
}

#endif

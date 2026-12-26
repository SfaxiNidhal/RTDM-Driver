#include <assert.h>
#include <stdio.h>
#include "../src/include/radar_logic.h"

int main(void)
{
	assert(radar_echo_to_mm(0) == 0);
	assert(radar_echo_to_mm(5831) == 1000);
	assert(radar_zone_from_mm(150) == ZONE_DANGER);
	assert(radar_zone_from_mm(151) == ZONE_PROCHE);
	assert(radar_zone_from_mm(400) == ZONE_PROCHE);
	assert(radar_zone_from_mm(401) == ZONE_LOIN);
	assert(radar_zone_from_mm(699) == ZONE_LOIN);
	assert(radar_zone_from_mm(700) == ZONE_LIBRE);
	puts("[OK] calcul de distance et limites des 4 zones");
	return 0;
}

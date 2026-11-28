/* usage: host_test <tle file> <lat> <lon> <from unix> <days> <min_el> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "orbit.h"
int main(int c, char **v) {
	char l[3][100]; int n = 0; FILE *f = fopen(v[1], "r");
	while (n < 3 && fgets(l[n], 100, f)) { l[n][strcspn(l[n], "\r\n")] = 0; if (l[n][0]) n++; }
	Orbit o; if (!orbit_from_tle(&o, l[n - 2], l[n - 1])) return 1;
	double from = atof(v[4]), end = from + atof(v[5]) * 86400; Pass p;
	while (orbit_next_pass(&o, from, end - from, atof(v[2]), atof(v[3]), atof(v[6]), &p)) {
		printf("%u %u %u %.1f %.0f %.0f\n", p.aos, p.tca, p.los, p.max_el, p.az_aos, p.az_los);
		from = p.los + 60;
	}
	return 0;
}

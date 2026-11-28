/* Small satellite pass predictor: TLE mean elements propagated with J2 secular rates.
 * Not SGP4 (no short-period terms): position is good to roughly 10-20 km for a near-circular
 * low orbit with a TLE a few days old, i.e. pass times within a few seconds. Enough to decide
 * when to switch a receiver on. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
	double epoch;       /* unix time of the element set */
	double incl, raan, ecc, argp, manom;   /* radians */
	double n;           /* mean motion, rad/s (J2-corrected) */
	double ndot2;       /* half the mean motion derivative, rad/s^2 */
	double a;           /* semi-major axis, km */
	double raan_dot, argp_dot, m_dot;      /* rad/s */
	int valid;
} Orbit;
typedef struct { uint32_t aos, tca, los; float max_el, az_aos, az_los; } Pass;

int orbit_from_tle(Orbit *o, const char *line1, const char *line2);
/* Elevation and azimuth (degrees) from an observer at lat/lon (degrees), height km, at unix time t */
void orbit_look(const Orbit *o, double t, double lat, double lon, double h_km, double *el, double *az);
/* Next pass that starts (or is under way) after unix time `from`, with max elevation >= min_el.
 * Searches up to `horizon_s` seconds ahead. Returns 1 if found. */
int orbit_next_pass(const Orbit *o, double from, double horizon_s, double lat, double lon, double min_el, Pass *p);
#ifdef __cplusplus
}
#endif

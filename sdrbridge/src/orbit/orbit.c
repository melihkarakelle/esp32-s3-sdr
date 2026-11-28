#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "orbit.h"

#define MU 398600.8          /* km^3/s^2 */
#define RE 6378.135          /* km */
#define J2 1.082616e-3
#define D2R (M_PI / 180.0)
#define TWO_PI (2.0 * M_PI)

static double field(const char *s, int from, int len) {   /* 1-based columns */
	char b[24];
	if (len > 23) len = 23;
	memcpy(b, s + from - 1, len); b[len] = 0;
	return atof(b);
}

static double days_to_unix(int year, double doy) {
	/* days from 1970-01-01 to Jan 0 of `year` */
	long y = year - 1;
	long days = y * 365 + y / 4 - y / 100 + y / 400 - 719162;
	return (days + doy - 1.0) * 86400.0;
}

int orbit_from_tle(Orbit *o, const char *l1, const char *l2) {
	memset(o, 0, sizeof *o);
	if (strlen(l1) < 68 || strlen(l2) < 68 || l1[0] != '1' || l2[0] != '2') return 0;
	int yy = (int)field(l1, 19, 2);
	o->epoch = days_to_unix(yy < 57 ? 2000 + yy : 1900 + yy, field(l1, 21, 12));
	double ndot = field(l1, 34, 10);                      /* rev/day^2, already halved in the TLE */
	o->incl = field(l2, 9, 8) * D2R;
	o->raan = field(l2, 18, 8) * D2R;
	o->ecc = field(l2, 27, 7) * 1e-7;
	o->argp = field(l2, 35, 8) * D2R;
	o->manom = field(l2, 44, 8) * D2R;
	double n0 = field(l2, 53, 11) * TWO_PI / 86400.0;     /* rad/s, Kozai mean motion */
	if (n0 <= 0 || o->ecc >= 1) return 0;
	/* un-Kozai, as SGP4 does */
	double ci = cos(o->incl), e2 = o->ecc * o->ecc, beta = sqrt(1 - e2);
	double k2 = 0.5 * J2 * RE * RE;
	double a1 = cbrt(MU / (n0 * n0));
	double d1 = 1.5 * k2 * (3 * ci * ci - 1) / (a1 * a1 * beta * beta * beta);
	double a0 = a1 * (1 - d1 / 3 - d1 * d1 - 134.0 / 81.0 * d1 * d1 * d1);
	double d0 = 1.5 * k2 * (3 * ci * ci - 1) / (a0 * a0 * beta * beta * beta);
	o->n = n0 / (1 + d0);
	o->a = a0 / (1 - d0);
	double p = o->a * (1 - e2), f = J2 * (RE / p) * (RE / p) * o->n;
	o->raan_dot = -1.5 * f * ci;
	o->argp_dot = 0.75 * f * (5 * ci * ci - 1);
	o->m_dot = o->n * (1 + 0.75 * J2 * (RE / p) * (RE / p) * beta * (3 * ci * ci - 1));
	o->ndot2 = ndot * TWO_PI / (86400.0 * 86400.0);
	o->valid = 1;
	return 1;
}

static double gmst(double t) {
	double d = t / 86400.0 + 2440587.5 - 2451545.0;       /* days since J2000 */
	double T = d / 36525.0;
	double g = 280.46061837 + 360.98564736629 * d + 0.000387933 * T * T;
	return fmod(g, 360.0) * D2R;
}

void orbit_look(const Orbit *o, double t, double lat, double lon, double h_km, double *el, double *az) {
	double dt = t - o->epoch;
	double M = o->manom + o->m_dot * dt + o->ndot2 * dt * dt;
	double w = o->argp + o->argp_dot * dt, W = o->raan + o->raan_dot * dt;
	double E = M;
	for (int i = 0; i < 6; i++) E -= (E - o->ecc * sin(E) - M) / (1 - o->ecc * cos(E));
	double xo = o->a * (cos(E) - o->ecc), yo = o->a * sqrt(1 - o->ecc * o->ecc) * sin(E);
	double cw = cos(w), sw = sin(w), cW = cos(W), sW = sin(W), ci = cos(o->incl), si = sin(o->incl);
	double x = (cW * cw - sW * sw * ci) * xo + (-cW * sw - sW * cw * ci) * yo;
	double y = (sW * cw + cW * sw * ci) * xo + (-sW * sw + cW * cw * ci) * yo;
	double z = (sw * si) * xo + (cw * si) * yo;
	double g = gmst(t), cg = cos(g), sg = sin(g);
	double xe = x * cg + y * sg, ye = -x * sg + y * cg, ze = z;
	double la = lat * D2R, lo = lon * D2R, fl = 1 / 298.257223563, ee = fl * (2 - fl);
	double N = 6378.137 / sqrt(1 - ee * sin(la) * sin(la));
	double ox = (N + h_km) * cos(la) * cos(lo), oy = (N + h_km) * cos(la) * sin(lo), oz = (N * (1 - ee) + h_km) * sin(la);
	double dx = xe - ox, dy = ye - oy, dz = ze - oz;
	double s = sin(la) * cos(lo) * dx + sin(la) * sin(lo) * dy - cos(la) * dz;
	double e = -sin(lo) * dx + cos(lo) * dy;
	double u = cos(la) * cos(lo) * dx + cos(la) * sin(lo) * dy + sin(la) * dz;
	*el = asin(u / sqrt(dx * dx + dy * dy + dz * dz)) / D2R;
	double a = atan2(e, -s) / D2R;
	*az = a < 0 ? a + 360 : a;
}

static double refine(const Orbit *o, double lo_t, double hi_t, double lat, double lon) {
	/* elevation crosses zero between lo_t and hi_t: bisect to one second */
	double el, az, el_lo;
	orbit_look(o, lo_t, lat, lon, 0, &el_lo, &az);
	while (hi_t - lo_t > 1.0) {
		double mid = 0.5 * (lo_t + hi_t);
		orbit_look(o, mid, lat, lon, 0, &el, &az);
		if ((el > 0) == (el_lo > 0)) { lo_t = mid; el_lo = el; } else hi_t = mid;
	}
	return hi_t;
}

int orbit_next_pass(const Orbit *o, double from, double horizon_s, double lat, double lon, double min_el, Pass *p) {
	const double step = 30;
	double el, az, prev_el, t = from;
	if (!o->valid) return 0;
	orbit_look(o, t, lat, lon, 0, &prev_el, &az);
	int up = prev_el > 0;
	double aos = from, max_el = prev_el, tca = from, az_aos = az;
	for (t += step; t < from + horizon_s; t += step) {
		orbit_look(o, t, lat, lon, 0, &el, &az);
		if (!up && el > 0) {
			up = 1; aos = refine(o, t - step, t, lat, lon); max_el = el; tca = t;
			double e2; orbit_look(o, aos, lat, lon, 0, &e2, &az_aos);
		} else if (up && el > max_el) { max_el = el; tca = t; }
		else if (up && el <= 0) {
			if (max_el >= min_el) {
				double los = refine(o, t - step, t, lat, lon), e2, a2;
				/* refine the peak around the coarse maximum */
				for (double q = tca - step; q <= tca + step; q += 2) { orbit_look(o, q, lat, lon, 0, &e2, &a2); if (e2 > max_el) { max_el = e2; tca = q; } }
				orbit_look(o, los, lat, lon, 0, &e2, &a2);
				p->aos = (uint32_t)aos; p->tca = (uint32_t)tca; p->los = (uint32_t)los;
				p->max_el = (float)max_el; p->az_aos = (float)az_aos; p->az_los = (float)a2;
				return 1;
			}
			up = 0; max_el = -90;
		}
		prev_el = el;
	}
	return 0;
}

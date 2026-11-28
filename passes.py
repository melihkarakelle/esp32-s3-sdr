# Next Meteor M2-4 passes over the receiver location. Times are UK local.
# usage: .venv/bin/python passes.py [days=3] [min_elevation=20]
import sys, math, urllib.request, os, time, datetime as dt
from zoneinfo import ZoneInfo
from sgp4.api import Satrec, jday
# receiver location comes from secret/wifi.env.txt (LAT=, LON=), which is not in the repository
_env = dict(l.strip().split('=', 1) for l in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'secret/wifi.env.txt')) if '=' in l and not l.startswith('#'))
LAT, LON, ALT = float(_env['LAT']), float(_env['LON']), 0.015  # deg, deg, km
TLE = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'tle/m24.tle')
if not os.path.exists(TLE) or time.time() - os.path.getmtime(TLE) > 2 * 86400:
    os.makedirs(os.path.dirname(TLE), exist_ok=True)
    urllib.request.urlretrieve('https://celestrak.org/NORAD/elements/gp.php?CATNR=59051&FORMAT=TLE', TLE)
l = [x.strip() for x in open(TLE) if x.strip()]
sat = Satrec.twoline2rv(l[1], l[2])
days = float(sys.argv[1]) if len(sys.argv) > 1 else 3
minel = float(sys.argv[2]) if len(sys.argv) > 2 else 20
la, lo = math.radians(LAT), math.radians(LON)
def look(t):
    jd, fr = jday(t.year, t.month, t.day, t.hour, t.minute, t.second + t.microsecond / 1e6)
    e, r, v = sat.sgp4(jd, fr)
    T = (jd - 2451545.0 + fr) / 36525
    g = math.radians((280.46061837 + 360.98564736629 * (jd - 2451545.0 + fr) + 0.000387933 * T * T) % 360)
    x = r[0] * math.cos(g) + r[1] * math.sin(g); y = -r[0] * math.sin(g) + r[1] * math.cos(g); z = r[2]
    a, f = 6378.137, 1 / 298.257223563; e2 = f * (2 - f)
    N = a / math.sqrt(1 - e2 * math.sin(la) ** 2)
    ox = (N + ALT) * math.cos(la) * math.cos(lo); oy = (N + ALT) * math.cos(la) * math.sin(lo); oz = (N * (1 - e2) + ALT) * math.sin(la)
    dx, dy, dz = x - ox, y - oy, z - oz
    s = math.sin(la) * math.cos(lo) * dx + math.sin(la) * math.sin(lo) * dy - math.cos(la) * dz
    ee = -math.sin(lo) * dx + math.cos(lo) * dy
    u = math.cos(la) * math.cos(lo) * dx + math.cos(la) * math.sin(lo) * dy + math.sin(la) * dz
    return math.degrees(math.asin(u / math.sqrt(dx * dx + dy * dy + dz * dz))), math.degrees(math.atan2(ee, -s)) % 360
def comp(a): return ['K', 'KD', 'D', 'GD', 'G', 'GB', 'B', 'KB'][int((a + 22.5) // 45) % 8]
t = dt.datetime.now(dt.timezone.utc).replace(microsecond=0); end = t + dt.timedelta(days=days)
uk = ZoneInfo('Europe/London'); up = None
print('baslangic  bitis  sure  tepe   en yuksek aci  yon (dogus > tepe > batis)')
while t < end:
    el, az = look(t)
    if el > 0 and up is None: up = dict(t0=t, az0=az, mx=el, tm=t, azm=az)
    elif el > 0 and el > up['mx']: up.update(mx=el, tm=t, azm=az)
    elif el <= 0 and up:
        if up['mx'] >= minel:
            print('%s  %s  %2d dk  %s  %2.0f°  %s > %s > %s' % (up['t0'].astimezone(uk).strftime('%a %d.%m %H:%M'), t.astimezone(uk).strftime('%H:%M'),
                  round((t - up['t0']).total_seconds() / 60), up['tm'].astimezone(uk).strftime('%H:%M'), up['mx'], comp(up['az0']), comp(up['azm']), comp(az)))
        up = None
    t += dt.timedelta(seconds=10)

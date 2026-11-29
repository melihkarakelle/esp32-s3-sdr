# Print the board's scheduler state. usage: sched_state.py [host]
import sys, json, time, urllib.request
host = sys.argv[1] if len(sys.argv) > 1 else 'esp32-sdr.local'
j = json.load(urllib.request.urlopen('http://%s/state' % host, timeout=8)); s = j['sched']
print('up %ds  clock %s (mac %d)  elements %.1f d old, fetched %s  storage free %d kB  auto %d rec %d saving %d  msg "%s"' % (
    j['up'], s['time'], time.time(), (time.time() - s['tle']) / 86400, 'yes' if s['tlefetched'] else 'no', s['fs'], s['auto'], s['rec'], s['saving'], s['msg']))
for p in s['next']:
    print('   %s - %s  max %d deg  az %d > %d' % (time.strftime('%a %d.%m %H:%M:%S', time.localtime(p[0])), time.strftime('%H:%M:%S', time.localtime(p[1])), p[2], p[3], p[4]))

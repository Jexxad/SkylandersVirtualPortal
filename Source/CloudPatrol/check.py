"""Check the portal of a running Cloud Patrol, as VirtPort phones use it.  It leaves the portal empty.

    py -I check.py HOST:PORT FIGURE.dump        (adb forward tcp:15680 tcp:5678, then 127.0.0.1:15680)
"""
import json, os, sys, urllib.error, urllib.request

BASE, DUMP = 'http://' + sys.argv[1], open(sys.argv[2], 'rb').read()
ICONS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'SkylandersApp', 'www', 'assets', 'achievements', 'cloudpatrol')


def call(path, body=None):
    try:
        with urllib.request.urlopen(urllib.request.Request(BASE + path, body), timeout=5) as r:
            return r.status, r.read()
    except urllib.error.HTTPError as e:
        return e.code, e.read()


assert call('/ping') == (200, b'PONG')
assert json.loads(call('/info')[1]) == {'emulator': 'Cloud Patrol', 'portal': 'skylanders-mobile', 'game': 'cloudpatrol', 'slotCount': 1}
ach = json.loads(call('/achievements')[1])['achievements']
assert len(ach) == 31 and all(a['title'] and a['description'] and a['group'] and 0 <= a['pct'] <= 100 and
                              a['done'] == (a['pct'] == 100) and a['when'] is None for a in ach)
assert {a['id'] + '.png' for a in ach} == set(os.listdir(ICONS))
assert call('/upload?slot=0&deviceId=checkA', DUMP) == (200, b'OK')
assert call('/upload?slot=0&deviceId=checkB', DUMP)[0] == 409
assert call('/upload?slot=1&deviceId=checkA', DUMP)[0] == 400
assert call('/upload?slot=0&deviceId=checkA', DUMP[:100])[0] == 400
assert call('/?cmd=SUMMON&slot=0&deviceId=checkA') == (200, b'SUMMON OK')
assert call('/download?slot=0') == (200, DUMP)
assert json.loads(call('/slots')[1]) == {'slots': [{'slot': 0, 'owner': 'checkA'}]}
assert call('/?cmd=CLEAR&slot=0&deviceId=checkA') == (200, b'CLEAR OK')
print('ok; earned:', [a['id'] for a in ach if a['done']])

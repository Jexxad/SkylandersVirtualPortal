"""Self-check for virtport_server.py over real HTTP.

usage: py -I test_virtport_server.py PATH\\TO\\Skylanders-Battlegrounds-Revival\\BattlegroundsManager
"""
import json, os, sys, tempfile, time, urllib.error, urllib.request

sys.path.insert(0, sys.argv[1])               # virtual_portal.py
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import virtual_portal as vp                   # noqa: E402
import virtport_server as vs                  # noqa: E402

PORT = 15678
backend = vp.Backend()
folder = tempfile.mkdtemp()
ach = [{'id': 'combatant', 'title': 'Combatant', 'total': 1, 'pct': 100, 'done': True}]
assert vs.start(backend, folder, lambda: ach, PORT)
B = 'http://127.0.0.1:%d' % PORT


def get(path, data=None):
    try:
        with urllib.request.urlopen(urllib.request.Request(B + path, data), timeout=3) as r:
            return r.status, r.read()
    except urllib.error.HTTPError as e:
        return e.code, e.read()


fig = bytes(range(256)) * 4
assert get('/ping') == (200, b'PONG')
assert json.loads(get('/info')[1])['emulator'] == 'Battlegrounds'
assert json.loads(get('/achievements')[1])['achievements'][0]['done']
assert get('/claim?slot=3&deviceId=A')[0] == 200                 # Swapper half slot
assert get('/claim?slot=3&deviceId=B')[0] == 409
assert get('/claim?slot=5&deviceId=B')[0] == 400
assert get('/upload?slot=3&deviceId=A', fig[:10])[0] == 400
assert get('/upload?slot=3&deviceId=A', fig)[0] == 200
assert get('/?cmd=SUMMON&slot=3&deviceId=A')[0] == 200
assert backend.slots[vs.BACKEND_OFFSET + 3].block(1) == fig[16:32]
backend.slots[vs.BACKEND_OFFSET + 3].write_block(1, b'\xff' * 16)    # the game saves progress
assert get('/download?slot=3')[1][16:32] == b'\xff' * 16
assert json.loads(get('/slots')[1])['slots'][3]['owner'] == 'A'
assert get('/?cmd=CLEAR&slot=3&deviceId=B')[0] == 409
assert get('/?cmd=CLEAR&slot=3&deviceId=A')[0] == 200
assert backend.slots[vs.BACKEND_OFFSET + 3] is None
# a phone that stops sending heartbeats loses its figure
get('/upload?slot=0&deviceId=C', fig); get('/?cmd=SUMMON&slot=0&deviceId=C')
vs.HEARTBEAT_TIMEOUT = 0.5
time.sleep(1)
assert json.loads(get('/slots')[1])['slots'][0]['owner'] == ''
assert backend.slots[vs.BACKEND_OFFSET] is None
print('ok')

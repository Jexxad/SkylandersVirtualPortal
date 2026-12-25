import json, subprocess, sys, time, urllib.error, urllib.request, threading
p = subprocess.Popen([sys.argv[1]], stdout=subprocess.PIPE, text=True)
out = []
threading.Thread(target=lambda: [out.append(l.strip()) for l in p.stdout], daemon=True).start()
B = 'http://127.0.0.1:5678'
def get(path, data=None):
    try:
        with urllib.request.urlopen(urllib.request.Request(B + path, data), timeout=3) as r:
            return r.status, r.read()
    except urllib.error.HTTPError as e:
        return e.code, e.read()
try:
    time.sleep(0.5)
    fig = bytes([0x2a, 0x00] + [i & 0xff for i in range(1022)])   # block 1 begins at 16
    assert get('/ping') == (200, b'PONG')
    info = json.loads(get('/info')[1]); assert info['emulator'] == 'Battlegrounds' and info['slotCount'] == 3, info
    a = json.loads(get('/achievements')[1])['achievements']
    assert len(a) == 31 and a[0]['title'] == 'The First of Many', a[0]
    got = {x['id']: (x['pct'], x['done']) for x in a}
    assert got['combatant'] == (100, True) and got['living_large'] == (50, False), (got['combatant'], got['living_large'])
    assert get('/claim?slot=0&deviceId=dev_A')[0] == 200
    assert get('/claim?slot=0&deviceId=dev_B')[0] == 409
    assert get('/claim?slot=0&deviceId=bad"id')[0] == 400
    assert get('/claim?slot=9&deviceId=dev_B')[0] == 400
    assert get('/upload?slot=0&deviceId=dev_A', fig[:100])[0] == 400
    assert get('/upload?slot=0&deviceId=dev_A', fig)[0] == 200
    assert get('/?cmd=SUMMON&slot=0&deviceId=dev_A')[0] == 200
    get('/upload?slot=3&deviceId=dev_B', fig); assert get('/?cmd=SUMMON&slot=3&deviceId=dev_B')[0] == 200
    for _ in range(30):
        get('/heartbeat?deviceId=dev_A'); get('/heartbeat?deviceId=dev_B'); time.sleep(0.1)
    d = get('/download?slot=0')[1]
    assert len(d) == 1024 and d[80:96] == b'\xab' * 16 and d[16:32] == fig[16:32], d[80:96]
    s = json.loads(get('/slots')[1])['slots']; assert s[0]['owner'] == 'dev_A' and s[3]['owner'] == 'dev_B', s
    assert get('/?cmd=CLEAR&slot=0&deviceId=dev_B')[0] == 409
    assert get('/?cmd=CLEAR&slot=0&deviceId=dev_A')[0] == 200
    time.sleep(0.5)
    # dev_B stops sending heartbeats: slot 3 comes off after 10 s
    time.sleep(11)
    assert json.loads(get('/slots')[1])['slots'][3]['owner'] == ''
    time.sleep(0.5)
    assert get('/nope')[0] == 405
finally:
    p.kill()
time.sleep(0.3)
print('\n'.join(l for l in out if l.startswith(('STATUS','VirtPort','REPLY'))))
log = '\n'.join(out)
assert 'STATUS 3 active 1' in log or 'STATUS c3 active 1' in log, 'slot 0 added'
assert 'STATUS c1 active 1' in log or 'STATUS c3 active 1' in log or 'STATUS c0 active 1' in log, 'slot 3 added'
assert 'Q 10 blk 1 first 0e' in log and 'RECORD toy' in log
assert 'Q 01 blk 1' in log      # empty slot read after CLEAR / before
print('ALL OK')

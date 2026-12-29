# Phones that open a connection and go quiet must not block the others.
import socket, subprocess, sys, time, urllib.request
p = subprocess.Popen([sys.argv[1]], stdout=subprocess.DEVNULL)
time.sleep(1)
idle = [socket.create_connection(('127.0.0.1', 5678)) for _ in range(3)]
ok = 0
for i in range(10):
    t = time.time()
    try:
        ok += urllib.request.urlopen('http://127.0.0.1:5678/ping', timeout=0.6).read() == b'PONG'
    except Exception as e:
        print('ping', i, 'failed after', round(time.time() - t, 2), 's')
    time.sleep(0.2)
p.kill()
print('pings answered:', ok, 'of 10')
assert ok == 10
print('STALL OK')

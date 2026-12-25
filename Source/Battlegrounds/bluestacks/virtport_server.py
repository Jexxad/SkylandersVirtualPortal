"""VirtPort Wi-Fi bridge for the Battlegrounds Manager (Skylanders Battlegrounds revival).

Phones running VirtPort find this server on port 5678 and put figures on the Manager's virtual
portal, the same way they do with Cemu, Dolphin, RPCS3 and Azahar. The game itself is not changed:
it keeps talking to the Manager on 127.0.0.1:7777.

VirtPort slots:
    0, 1  the two Skylanders the game allows
    2     the Treasure Chest (or any magic item)
    3, 4  Swapper Mode: the other half (top or bottom) of the Skylander in slot 0 / 1.
          The game counts a top and a bottom as one Skylander.

Endpoints: /ping /info /heartbeat /slots /claim /upload /download /?cmd=SUMMON /?cmd=CLEAR,
plus /achievements (the 31 achievements the Manager tracks, with progress).
"""
import json
import os
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

import virtual_portal as vp

PORT = 5678
SLOTS = 3               # what VirtPort shows normally
SWAPPER_SLOTS = 5       # with Swapper Mode on
FIGURE_SIZE = 0x400
BACKEND_OFFSET = 8      # VirtPort slot n is the portal's slot 8 + n, clear of the Manager's own figures
HEARTBEAT_TIMEOUT = 10  # seconds without a heartbeat before a phone's figures come off
INFO = {'emulator': 'Battlegrounds', 'portal': 'skylanders-mobile', 'slotCount': SLOTS,
        'swapperSlotCount': SWAPPER_SLOTS}


class Bridge:
    def __init__(self, backend, folder, achievements=lambda: []):
        self.backend = backend
        self.folder = folder
        self.achievements = achievements
        self.owners = [''] * SWAPPER_SLOTS
        self.heartbeats = {}
        self.lock = threading.Lock()
        os.makedirs(folder, exist_ok=True)

    def path(self, slot):
        return os.path.join(self.folder, 'Slot%d.bin' % slot)

    def figure(self, slot):
        """The figure on the portal from this slot's file, if it is there now."""
        fig = self.backend.slots[BACKEND_OFFSET + slot]
        return fig if fig is not None and os.path.normcase(fig.path) == os.path.normcase(self.path(slot)) else None

    def expire(self):
        now = time.time()
        for slot, owner in enumerate(self.owners):
            if owner and now - self.heartbeats.get(owner, 0) > HEARTBEAT_TIMEOUT:
                if self.figure(slot):
                    self.backend.remove(BACKEND_OFFSET + slot)
                self.owners[slot] = ''

    def can_use(self, slot, device):
        return not self.owners[slot] or self.owners[slot] == device or not device

    def claim(self, slot, device):
        if device:
            self.owners[slot] = device
            self.heartbeats[device] = time.time()

    def handle(self, method, target, body):
        """-> (status, content type, body bytes)"""
        url = urlparse(target)
        q = {k: v[0] for k, v in parse_qs(url.query).items()}
        cmd, device = q.get('cmd', '').upper(), q.get('deviceId', '')
        try:
            slot = int(q.get('slot', ''))
        except ValueError:
            slot = -1
        valid = 0 <= slot < SWAPPER_SLOTS
        text = lambda code, s: (code, 'text/plain', s.encode())
        with self.lock:
            self.expire()
            if url.path == '/ping':
                return text(200, 'PONG')
            if url.path == '/info':
                return 200, 'application/json', json.dumps(INFO).encode()
            if url.path == '/achievements':
                return 200, 'application/json', json.dumps({'achievements': self.achievements()}).encode()
            if url.path == '/heartbeat':
                if device:
                    self.heartbeats[device] = time.time()
                return text(200, 'OK')
            if url.path == '/slots':
                return 200, 'application/json', json.dumps(
                    {'slots': [{'slot': i, 'owner': o} for i, o in enumerate(self.owners)]}).encode()
            if url.path in ('/claim', '/upload', '/download') or (url.path == '/' and cmd in ('SUMMON', 'CLEAR')):
                if not valid:
                    return text(400, 'Invalid slot')
            else:
                return text(405, 'Method Not Allowed')
            if url.path == '/download':
                fig = self.figure(slot)
                if fig:
                    return 200, 'application/octet-stream', bytes(fig.data)
                try:
                    with open(self.path(slot), 'rb') as fh:
                        return 200, 'application/octet-stream', fh.read()
                except OSError:
                    return text(404, 'File not found')
            if url.path == '/claim' and not device:
                return text(400, 'Invalid parameters')
            if not self.can_use(slot, device):
                return text(409, 'Slot owned by another device')
            if url.path == '/claim':
                self.claim(slot, device)
                return text(200, 'CLAIMED')
            if url.path == '/upload':
                if method != 'POST' or len(body) != FIGURE_SIZE:
                    return text(400, 'Invalid Skylander file')
                with open(self.path(slot), 'wb') as fh:
                    fh.write(body)
                self.claim(slot, device)
                return text(200, 'OK')
            if cmd == 'SUMMON':
                if not os.path.exists(self.path(slot)):
                    return text(404, 'File not found')
                self.backend.remove(BACKEND_OFFSET + slot)
                self.backend.place(vp.Figure(self.path(slot), True), BACKEND_OFFSET + slot)
                self.claim(slot, device)
                return text(200, 'SUMMON OK')
            # CLEAR
            if self.figure(slot):
                self.backend.remove(BACKEND_OFFSET + slot)
            self.owners[slot] = ''
            return text(200, 'CLEAR OK')


def start(backend, folder, achievements=lambda: [], port=PORT):
    """Serve VirtPort on every network address (0.0.0.0) in a background thread.
    Returns the server, or None if the port is taken (the Manager keeps working without it)."""
    bridge = Bridge(backend, folder, achievements)

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def reply(self, code, ctype, body):
            self.send_response(code)
            self.send_header('Content-Type', ctype)
            self.send_header('Content-Length', str(len(body)))
            self.send_header('Access-Control-Allow-Origin', '*')
            self.send_header('Access-Control-Allow-Methods', 'GET, POST, OPTIONS')
            self.send_header('Access-Control-Allow-Headers', 'Content-Type, X-Device-Id')
            self.send_header('Connection', 'close')
            self.end_headers()
            self.wfile.write(body)

        def do_OPTIONS(self):
            self.reply(200, 'text/plain', b'')

        def do_GET(self):
            self.reply(*bridge.handle('GET', self.path, b''))

        def do_POST(self):
            n = int(self.headers.get('Content-Length') or 0)
            if not 0 <= n <= FIGURE_SIZE:
                return self.reply(400, 'text/plain', b'Invalid Skylander file')
            self.reply(*bridge.handle('POST', self.path, self.rfile.read(n)))

    try:
        httpd = ThreadingHTTPServer(('0.0.0.0', port), Handler)
    except OSError as e:
        vp.log('VirtPort bridge could not open port', port, '-', e)
        return None
    httpd.daemon_threads = True
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    vp.log('VirtPort bridge listening on port', port)
    return httpd

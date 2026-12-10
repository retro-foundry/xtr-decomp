"""Exercise the staged XTR web build with real Chromium peers and local signaling."""

import argparse
import json
import re
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Lock, Thread
from urllib.parse import parse_qs, urlparse

from playwright.sync_api import sync_playwright
from websockets.exceptions import ConnectionClosed
from websockets.sync.server import serve


def wire(room, peer, connection, rooms, lock):
    def send(socket, message):
        try:
            socket.send(json.dumps(message))
        except ConnectionClosed:
            pass

    with lock:
        peers = rooms.setdefault(room, {})
        role = 'host' if not peers else 'guest'
        peers[peer] = connection
        send(connection, dict(type='welcome', peers=list(peers), role=role))
        for socket in peers.values():
            send(socket, dict(type='peers', peers=list(peers)))
    try:
        for packet in connection:
            message = json.loads(packet)
            with lock:
                target = peers.get(message['to'])
                if target:
                    send(target, dict(message, **{'from': peer}))
    finally:
        with lock:
            del peers[peer]
            for socket in peers.values():
                send(socket, dict(type='peers', peers=list(peers)))
            if not peers:
                del rooms[room]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('site', type=Path, help='generated CMake site directory')
    parser.add_argument('--browser', help='alternate Chromium executable')
    args = parser.parse_args()
    site = args.site.resolve()
    lock = Lock()
    rooms = {}

    def ws(connection):
        address = parse_qs(urlparse(connection.request.path).query)
        wire(address['room'][0], address['peer'][0], connection, rooms, lock)

    signal = serve(ws, '127.0.0.1', 0)
    signal_port = signal.socket.getsockname()[1]

    class Handler(SimpleHTTPRequestHandler):
        def log_message(self, *_):
            pass

        def do_GET(self):
            if urlparse(self.path).path == '/':
                data = (site / 'index.html').read_text(encoding='utf8')
                data = re.sub(r'(name="xtr-signaling" content=")[^"]*', r'\1', data)
                self.reply(data.encode(), 'text/html; charset=utf-8')
            else:
                super().do_GET()

        def do_POST(self):
            assert self.path == '/session'
            invite = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
            url = f"ws://127.0.0.1:{signal_port}/?room={invite['room']}&peer={invite['peer']}"
            self.reply(json.dumps(dict(wsUrl=url)).encode(), 'application/json')

        def reply(self, data, content_type):
            self.send_response(200)
            self.send_header('Content-Type', content_type)
            self.send_header('Content-Length', str(len(data)))
            self.end_headers()
            self.wfile.write(data)

    http = ThreadingHTTPServer(('127.0.0.1', 0), partial(Handler, directory=site))
    url = f'http://127.0.0.1:{http.server_port}/'
    Thread(target=signal.serve_forever, daemon=True).start()
    Thread(target=http.serve_forever, daemon=True).start()
    try:
        with sync_playwright() as playwright:
            browser = playwright.chromium.launch(executable_path=args.browser, args=[
                '--mute-audio', '--use-angle=swiftshader', '--enable-unsafe-swiftshader',
                '--disable-background-timer-throttling', '--disable-renderer-backgrounding',
            ])
            verify(browser, site, url)
    finally:
        signal.shutdown()
        http.shutdown()


def verify(browser, site, url):
    # Reuse the native split-screen test tape. The probe drives only the
    # menu setup and records the ports after the actual browser input adapter.
    tape = {}
    for row in (Path(__file__).resolve().parents[1] / 'tests/local_two_player.input').read_text().splitlines()[1:]:
        _, at, _, port, button, pressed = row.split()
        tape[at] = [1 - int(port), {0: 16, 5: 2}[int(button)], int(pressed)]
    host = browser.new_page(viewport={'width': 960, 'height': 540})
    host.add_init_script("""
        window.xtrFast = true;
        const raf = window.requestAnimationFrame.bind(window);
        let clock = 0;
        window.requestAnimationFrame = callback => raf(() => {
          clock += window.xtrFast ? 80 : 16.667;
          callback(clock);
        });
    """)
    input_probe = (site / 'input.js').read_text(encoding='utf8') + f"""
        const tape = {json.dumps(tape)};
        const sample = Controls.prototype.write;
        let field = 476;
        const playback = [0, 0];
        window.xtrProbe = {{ ports: [0, 0], seenRemote: 0, field }};
        Controls.prototype.write = function (mod) {{
          sample.call(this, mod);
          window.xtrProbe.mod = mod;
          window.xtrProbe.field = ++field;
          window.xtrProbe.racing = !!mod._xtr_web_racing();
          const at = this.address / 2;
          if (tape[field]) {{
            const [port, bit, down] = tape[field];
            if (down) playback[port] |= bit;
            else playback[port] &= ~bit;
          }}
          mod.HEAP16[at] |= playback[0];
          mod.HEAP16[at + 1] |= playback[1];
          mod.HEAPU8[this.address + 121] |= playback[1];
          window.xtrProbe.ports[0] = mod.HEAP16[at];
          window.xtrProbe.ports[1] = mod.HEAP16[at + 1];
          if (field >= 3540) window.xtrProbe.seenRemote |= mod.HEAP16[at];
        }};
    """
    host.route('**/input.js', lambda route: route.fulfill(body=input_probe, content_type='text/javascript'))
    errors = []
    host.on('pageerror', lambda error: errors.append(str(error)))
    host.goto(url)
    assert host.locator('input[type=file]').count() == 0
    host.get_by_role('button', name='Play XTR').click()
    host.wait_for_function('window.xtrProbe?.field > 800', timeout=30000)
    assert host.locator('#screen').evaluate('canvas => canvas.toDataURL().length') > 10000
    host.wait_for_function('window.xtrProbe?.racing', timeout=45000)
    host.wait_for_function('window.xtrProbe.field >= 3540')
    host.evaluate('window.xtrFast = false')
    host.wait_for_function('document.querySelector("canvas").width === 960')
    assert host.locator('#screen').bounding_box()['height'] == 540
    assert host.locator('#touch-controls').is_hidden()
    volume = host.get_by_role('slider', name='Volume')
    volume.fill('65')
    assert host.evaluate("localStorage.getItem('xtr:volume')") == '65'
    host.locator('#multiplayer').click()
    host.get_by_role('button', name='Create invite link').click()
    host.wait_for_function('!document.querySelector("#invite-row").hidden')
    invite = host.locator('#invite-link').input_value()
    guest = browser.new_page(viewport={'width': 390, 'height': 844}, is_mobile=True, has_touch=True)
    guest.on('pageerror', lambda error: errors.append(str(error)))
    assets = []
    guest.on('request', lambda request: assets.append(request.url) if 'xtr-game.' in request.url else None)
    guest.goto(invite)
    guest.get_by_role('button', name='Join match').click()
    guest.wait_for_function('document.querySelector("video").videoWidth > 0', timeout=30000)
    guest.wait_for_function("""() => {
      const video = document.querySelector('video');
      if (video.currentTime < 0.1) return false;
      const canvas = document.createElement('canvas');
      canvas.width = canvas.height = 24;
      const ctx = canvas.getContext('2d');
      ctx.drawImage(video, 0, 0, 24, 24);
      return ctx.getImageData(0, 0, 24, 24).data.some((v, i) => i % 4 !== 3 && v > 32);
    }""")
    guest.wait_for_function('document.querySelector("#remote-audio").srcObject?.getAudioTracks().length === 1')
    guest.wait_for_function('!document.querySelector("#touch-controls").hidden')
    assert guest.locator('#network-status').text_content() == 'Connected as Player 2'
    assert guest.locator('#screen').is_hidden() and not assets
    guest.keyboard.down('ArrowUp')
    host.wait_for_function('window.xtrProbe.ports.join(",") === "1,0"')
    guest.keyboard.up('ArrowUp')
    host.wait_for_function('window.xtrProbe.ports.join(",") === "0,0"')
    guest.get_by_role('button', name='Fire / Confirm').tap()
    host.wait_for_function('(window.xtrProbe.seenRemote & 16) !== 0')
    assert guest.locator('#touch-controls').bounding_box()['width'] <= 390
    guest.locator('#multiplayer').click()
    guest.get_by_role('button', name='Leave match').click()
    host.wait_for_function('document.querySelector("#network-status").textContent === "Waiting for Player 2"')
    assert not errors, errors
    print('XTR boots with bundled assets, enters a widescreen race, and shares real WebRTC video, audio and Player 2 input.')


if __name__ == '__main__':
    main()

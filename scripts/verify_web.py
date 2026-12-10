"""Exercise the staged XTR web build with real Chromium peers and local signaling."""

import argparse
import gzip
import json
import math
import re
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Lock, Thread
from urllib.parse import parse_qs, urlparse

from playwright.sync_api import sync_playwright
from websockets.exceptions import ConnectionClosed
from websockets.sync.server import serve


PAD_FIXTURE = """
    window.xtrTestPads = [];
    Object.defineProperty(navigator, 'getGamepads', { value: () => window.xtrTestPads });
    window.xtrAttachPad = (index, mapping, announce = true) => {
      const pad = { index, mapping, connected: true, axes: [0, 0], buttons: [] };
      for (let i = 0; i < (mapping === 'standard' ? 17 : 4); i++)
        pad.buttons.push({ pressed: false });
      window.xtrTestPads[index] = pad;
      if (announce) window.dispatchEvent(new Event('gamepadconnected'));
    };
    window.xtrDetachPad = index => {
      const pad = window.xtrTestPads[index];
      window.xtrTestPads[index] = null;
      window.dispatchEvent(Object.assign(new Event('gamepaddisconnected'), { gamepad: pad }));
    };
"""

FAST_CLOCK = """
    window.xtrFast = true;
    const raf = window.requestAnimationFrame.bind(window);
    let clock = 0;
    window.requestAnimationFrame = callback => raf(() => {
      clock += window.xtrFast ? (window.xtrOneField ? 20 : 80) : 16.667;
      callback(clock);
    });
"""

LOADER_PROBE = """
    window.xtrProgress = [];
    document.addEventListener('DOMContentLoaded', () => {
      const status = document.querySelector('#launch-status');
      new MutationObserver(records => {
        for (const record of records)
          for (const node of record.addedNodes) {
            const match = /([0-9]+)%/.exec(node.textContent);
            if (match) window.xtrProgress.push(Number(match[1]));
          }
      }).observe(status, { childList: true });
    });
"""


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
    # Match Pages: Content-Length is compressed, whereas fetch's body
    # reader yields decoded bytes.
    compressed = gzip.compress((site / 'xtr-game.data').read_bytes(), compresslevel=1)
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
            path = urlparse(self.path).path
            if path == '/':
                data = (site / 'index.html').read_text(encoding='utf8')
                data = re.sub(r'(name="xtr-signaling" content=")[^"]*', r'\1', data)
                self.reply(data.encode(), 'text/html; charset=utf-8')
            elif path == '/xtr-game.data':
                self.reply(compressed, 'application/octet-stream', encoding='gzip')
            else:
                super().do_GET()

        def do_POST(self):
            assert self.path == '/session'
            invite = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
            url = f"ws://127.0.0.1:{signal_port}/?room={invite['room']}&peer={invite['peer']}"
            self.reply(json.dumps(dict(wsUrl=url)).encode(), 'application/json')

        def reply(self, data, content_type, encoding=None):
            self.send_response(200)
            self.send_header('Content-Type', content_type)
            self.send_header('Content-Length', str(len(data)))
            if encoding:
                self.send_header('Content-Encoding', encoding)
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
            verify_menu_pixels(browser, url)
            verify_menu_exits(browser, site, url)
            verify_remap(browser, site, url)
            verify(browser, site, url)
    finally:
        signal.shutdown()
        http.shutdown()


def verify_menu_pixels(browser, url):
    # Materialize the reference 12× texture and its box mips. This checks
    # the shader's virtual mip construction as well as the Canvas2D path.
    w = h = 4
    source = [[((79*x + 91*y) % 256, (47*x + 61*y) % 256, (103*x + 37*y) % 256)
               for x in range(w)] for y in range(h)]
    bgra = [v for row in source for r, g, b in row for v in (b, g, r, 255)]
    cases = [(8, 8, True), (9, 11, True), (7, 5, True), (9, 11, False)]
    page = browser.new_page()
    page.goto(url)
    samples = page.evaluate("""async ({w, h, bgra, cases}) => {
      const version = new URL(document.querySelector('script[type=module]').src).search;
      const { openDisplay } = await import('./display.js' + version);
      const heap = new Uint8Array(bgra);
      const samples = [];
      for (const software of [false, true]) {
        const canvas = document.createElement('canvas');
        if (software) {
          const getContext = canvas.getContext.bind(canvas);
          canvas.getContext = (type, options) => type === 'webgl2' ? null : getContext(type, options);
        }
        const draw = openDisplay(canvas);
        for (const [ow, oh, menu] of cases) {
          if (software && !menu) continue;
          draw(heap, 0, w, h, w, ow, oh, menu);
          let rgba;
          if (software) rgba = canvas.getContext('2d').getImageData(0, 0, ow, oh).data;
          else {
            const gl = canvas.getContext('webgl2');
            rgba = new Uint8Array(ow * oh * 4);
            gl.readPixels(0, 0, ow, oh, gl.RGBA, gl.UNSIGNED_BYTE, rgba);
          }
          const rgb = [];
          for (let y = 0; y < oh; y++) {
            for (let x = 0; x < ow; x++) {
              const at = 4 * ((software ? y : oh - 1 - y) * ow + x);
              rgb.push(rgba[at], rgba[at+1], rgba[at+2]);
            }
          }
          samples.push({ software, ow, oh, menu, rgb });
        }
      }
      return samples;
    }""", dict(w=w, h=h, bgra=bgra, cases=cases))
    page.close()

    mips = [[[source[y // 12][x // 12] for x in range(w * 12)] for y in range(h * 12)]]
    for _ in range(4):
        src = mips[-1]
        mips.append([[tuple(sum(src[y+dy][x+dx][c] for dy in range(2) for dx in range(2)) / 4
                            for c in range(3))
                      for x in range(0, len(src[0]), 2)] for y in range(0, len(src), 2)])

    def sample_mip(image, x, y, ow, oh, c):
        iy, ix = len(image), len(image[0])
        px = max(0, min(ix - 1, (x + .5) * ix / ow - .5))
        py = max(0, min(iy - 1, (y + .5) * iy / oh - .5))
        x0, y0 = int(px), int(py)
        x1, y1 = min(x0 + 1, ix - 1), min(y0 + 1, iy - 1)
        return (lerp(lerp(image[y0][x0][c], image[y0][x1][c], px-x0),
                     lerp(image[y1][x0][c], image[y1][x1][c], px-x0), py-y0))

    def lerp(a, b, t):
        return a + (b - a) * t

    for result in samples:
        ow, oh = result['ow'], result['oh']
        integer = ow % w == 0 and oh % h == 0
        if integer:
            expected = [v for y in range(oh) for x in range(ow) for v in source[y*h//oh][x*w//ow]]
        elif result['menu']:
            lod = math.log2(12 * max(w / ow, h / oh))
            low = int(lod)
            blend = round((lod - low) * 255) / 255
            expected = [lerp(sample_mip(mips[low], x, y, ow, oh, c),
                             sample_mip(mips[low + 1], x, y, ow, oh, c), blend)
                        for y in range(oh) for x in range(ow) for c in range(3)]
        else:
            def overlap(p, span, texel, out):
                return max(0, min((p+1)*span, (texel+1)*out) - max(p*span, texel*out))
            expected = [
                sum(source[sy][sx][c] * overlap(x, w, sx, ow) * overlap(y, h, sy, oh)
                    for sy in range(h) for sx in range(w)) / (w * h)
                for y in range(oh) for x in range(ow) for c in range(3)
            ]
        delta = max(abs(a - b) for a, b in zip(result['rgb'], expected, strict=True))
        assert delta <= (0 if integer else 2), (result['software'], ow, oh, result['menu'], delta)
    print('Menu pixels match ZXSC at fractional zoom and are exact at integer zoom. Race filtering is unchanged.')


def verify_menu_exits(browser, site, url):
    # The same tape checks the exact parent menu addresses in the native
    # replay. Run it with the actual browser frontend and Wasm too.
    tape = {}
    data = Path(__file__).resolve().parents[1] / 'tests/setup_menu_exits.input'
    for row in data.read_text().splitlines()[1:]:
        _, field, _, _, button, pressed = row.split()
        tape[field] = [int(button), int(pressed)]
    page = browser.new_page(viewport={'width': 960, 'height': 540})
    page.add_init_script(PAD_FIXTURE + FAST_CLOCK + "xtrAttachPad(2, '', false);")
    input_probe = (site / 'input.js').read_text(encoding='utf8') + f"""
        const tape = {json.dumps(tape)};
        const sample = Controls.prototype.write;
        let field = 476;
        Controls.prototype.write = function (mod) {{
          const event = tape[++field];
          if (event) {{
            const [button, down] = event;
            const pad = window.xtrTestPads[2];
            if (button === 0) pad.buttons[0].pressed = !!down;
            else pad.axes[1] = (button === 4 ? -1 : 1) * down;
          }}
          sample.call(this, mod);
          window.xtrExitField = field;
          if (mod._xtr_web_racing()) window.xtrExitStartedRace = true;
        }};
    """
    page.route('**/input.js', lambda route: route.fulfill(body=input_probe, content_type='text/javascript'))
    page.goto(url)
    page.get_by_role('button', name='Play XTR').click()
    page.wait_for_function("""window.xtrExitField >= 3470 ||
        (window.xtrExitField && document.querySelector('#game').hidden)""", timeout=45000)
    assert page.locator('#screen').is_visible(), page.locator('#launch-status').text_content()
    assert not page.evaluate('window.xtrExitStartedRace')
    page.close()
    print('Browser returned from player count, game type, and Cup and Single Race engine selection.')


def verify_remap(browser, site, url):
    # Enter Change Controls, select 4 BUTTON and return to 1 BUTTON. Bind
    # Fire 1 to Accelerate and Fire 4 to Fire Weapon, then cancel another
    # redefinition to check it doesn't replace the completed map.
    tape = {}
    data = Path(__file__).resolve().parents[1] / 'tests/four_button_remap.input'
    for row in data.read_text().splitlines()[1:]:
        _, at, device, *args = row.split()
        tape[at] = [device, int(args[1]), int(args[-1])]
    page = browser.new_page(viewport={'width': 390, 'height': 844}, is_mobile=True, has_touch=True)
    page.add_init_script(LOADER_PROBE + PAD_FIXTURE + FAST_CLOCK + """
        localStorage.setItem('xtr:multiplayer-tip', 'seen');
        xtrAttachPad(2, '', false);
    """)
    input_probe = (site / 'input.js').read_text(encoding='utf8') + f"""
        const tape = {json.dumps(tape)};
        const sample = Controls.prototype.write;
        const directions = {{4: [1, -1], 5: [1, 1], 6: [0, -1], 7: [0, 1]}};
        const buttons = {{0: 0, 8: 2, 9: 3}};
        let field = 476;
        Controls.prototype.write = function (mod) {{
          const event = tape[++field];
          if (event) {{
            const [device, button, down] = event;
            const pad = window.xtrTestPads[2];
            if (device === 'K') {{
              window.dispatchEvent(new KeyboardEvent(down ? 'keydown' : 'keyup', {{ code: 'Escape' }}));
            }} else if (directions[button]) {{
              const [axis, sign] = directions[button];
              pad.axes[axis] = down * sign;
            }} else pad.buttons[buttons[button]].pressed = !!down;
          }}
          sample.call(this, mod);
          window.xtrRemap = {{ field, fs: mod.FS }};
        }};
    """
    page.route('**/input.js', lambda route: route.fulfill(body=input_probe, content_type='text/javascript'))
    page.goto(url)
    page.get_by_role('button', name='Play XTR').click()
    verify_multiplayer_tip(page)
    page.wait_for_function('window.xtrRemap?.field >= 3180', timeout=45000)
    progress = page.evaluate('window.xtrProgress')
    assert progress and 0 <= progress[0] < 100 and progress == sorted(progress) and progress[-1] == 100, progress[-12:]
    print(f'Gzip-compressed game data reports progress from {progress[0]}% through {progress[-1]}%.')
    read_bindings = "Array.from(xtrRemap.fs.readFile('/save/.controls').slice(0, 14))"
    expected = [1, 3, 0, 0, 0, 2, 4, 8, 1, 0, 0, 16, 0, 0]
    assert page.evaluate(read_bindings) == expected
    page.reload()
    page.get_by_role('button', name='Play XTR').click()
    verify_multiplayer_tip(page)
    page.wait_for_function('window.xtrRemap?.field >= 510', timeout=30000)
    assert page.evaluate(read_bindings) == expected
    page.close()
    print('Change Controls binds Fire 1 to Accelerate and Fire 4 to Fire Weapon, cancels safely, and saves across reload.')


def verify(browser, site, url):
    # Replay the menu setup through the browser gamepad adapter using a
    # four-button USB pad for P1 and a standard pad for P2.
    tape = {}
    for row in (Path(__file__).resolve().parents[1] / 'tests/local_two_player.input').read_text().splitlines()[1:]:
        _, at, _, port, button, pressed = row.split()
        tape[at] = [1 - int(port), {0: 16, 5: 2}[int(button)], int(pressed)]
    host = browser.new_page(viewport={'width': 960, 'height': 540})
    host.add_init_script(PAD_FIXTURE + FAST_CLOCK + """
        xtrAttachPad(2, '', false);
        xtrAttachPad(5, 'standard', false);
    """)
    input_probe = (site / 'input.js').read_text(encoding='utf8') + f"""
        const tape = {json.dumps(tape)};
        const sample = Controls.prototype.write;
        let field = 476;
        window.xtrProbe = {{ ports: [0, 0], seenRemote: 0, raceUploads: [], field }};
        Controls.prototype.write = function (mod) {{
          if (tape[++field]) {{
            const [port, bit, down] = tape[field];
            const pad = window.xtrTestPads[port === 1 ? 2 : 5];
            if (bit === 2) pad.axes[1] = down ? 1 : 0;
            else pad.buttons[port === 1 ? 3 : 0].pressed = !!down;
          }}
          sample.call(this, mod);
          // Do not let catch-up tick batches hide a short, wrongly sized
          // race frame at the transition out of the course picker.
          window.xtrOneField = field >= 2970 && field <= 3130;
          window.xtrProbe.mod = mod;
          window.xtrProbe.field = field;
          window.xtrProbe.racing = !!mod._xtr_web_racing();
          const at = this.address / 2;
          window.xtrProbe.ports[0] = mod.HEAP16[at];
          window.xtrProbe.ports[1] = mod.HEAP16[at + 1];
          if (field >= 3540) window.xtrProbe.seenRemote |= mod.HEAP16[at];
        }};
    """
    host.route('**/input.js', lambda route: route.fulfill(body=input_probe, content_type='text/javascript'))
    display_probe = (site / 'display.js').read_text(encoding='utf8').replace(
        'export function openDisplay(', 'function openActualDisplay(', 1) + """
        export function openDisplay(canvas) {
          const draw = openActualDisplay(canvas);
          return (heap, pixels, width, height, pitch, outWidth, outHeight, menu) => {
            const probe = window.xtrProbe;
            if (probe?.mod) {
              if (!probe.mod._xtr_web_racing()) probe.menuUpload = [width, height, outWidth, outHeight, menu];
              else if (probe.raceUploads.length < 12) probe.raceUploads.push([width, height, outWidth, outHeight, menu]);
            }
            draw(heap, pixels, width, height, pitch, outWidth, outHeight, menu);
          };
        }
    """
    host.route('**/display.js*', lambda route: route.fulfill(body=display_probe, content_type='text/javascript'))
    errors = []
    host.on('pageerror', lambda error: errors.append(str(error)))
    host.goto(url)
    assert host.locator('input[type=file]').count() == 0
    host.get_by_role('button', name='Play XTR').click()
    tip = verify_multiplayer_tip(host)
    host.get_by_role('button', name='Multiplayer').click()
    tip.wait_for(state='hidden')
    assert host.locator('#network-panel').is_visible()
    host.get_by_role('button', name='Multiplayer').click()
    host.wait_for_function('window.xtrProbe?.field > 800', timeout=30000)
    assert host.locator('#screen').evaluate('canvas => canvas.toDataURL().length') > 10000
    host.wait_for_function('window.xtrProbe?.racing', timeout=45000)
    host.wait_for_function('window.xtrProbe.raceUploads.length === 12')
    assert host.evaluate('window.xtrProbe.menuUpload') == [320, 256, 675, 540, True]
    uploads = host.evaluate('window.xtrProbe.raceUploads')
    assert uploads == [[960, 540, 960, 540, False]] * 12, uploads
    print('Menu retains 5:4, and the race renders at 960×540 from its first frame.')
    host.wait_for_function('window.xtrProbe.field >= 3540')
    host.evaluate('window.xtrFast = false')
    host.wait_for_function('document.querySelector("canvas").width === 960')
    assert host.locator('#screen').bounding_box()['height'] == 540
    assert host.locator('#touch-controls').is_hidden()
    verify_pad(host, host, 2, player=1)
    verify_pad(host, host, 5, player=0)
    host.evaluate('xtrTestPads[5].buttons[14].pressed = true')
    host.wait_for_function('window.xtrProbe.ports.join(",") === "4,0"')
    unplugged_at = host.evaluate('() => { xtrDetachPad(2); return window.xtrProbe.field; }')
    host.wait_for_function('field => window.xtrProbe.field > field && window.xtrProbe.ports.join(",") === "4,0"',
                           arg=unplugged_at)
    host.evaluate('xtrAttachPad(2, ""); xtrTestPads[5].buttons[14].pressed = false')
    host.wait_for_function('window.xtrProbe.ports.join(",") === "0,0"')
    volume = host.get_by_role('slider', name='Volume')
    volume.fill('65')
    assert host.evaluate("localStorage.getItem('xtr:volume')") == '65'
    host.locator('#multiplayer').click()
    host.get_by_role('button', name='Create invite link').click()
    host.wait_for_function('!document.querySelector("#invite-row").hidden')
    invite = host.locator('#invite-link').input_value()
    guest = browser.new_page(viewport={'width': 390, 'height': 844}, is_mobile=True, has_touch=True)
    guest.add_init_script(PAD_FIXTURE + "xtrAttachPad(4, '', false);")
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
    assert guest.locator('#multiplayer-tip').is_hidden()
    guest.keyboard.down('ArrowUp')
    host.wait_for_function('window.xtrProbe.ports.join(",") === "1,0"')
    guest.keyboard.up('ArrowUp')
    host.wait_for_function('window.xtrProbe.ports.join(",") === "0,0"')
    guest.get_by_role('button', name='Fire / Confirm').tap()
    host.wait_for_function('(window.xtrProbe.seenRemote & 16) !== 0')
    verify_pad(guest, host, 4, player=0)
    guest.evaluate('xtrTestPads[4].buttons[3].pressed = true')
    host.wait_for_function('window.xtrProbe.ports.join(",") === "128,0"')
    guest.evaluate('xtrDetachPad(4)')
    host.wait_for_function('window.xtrProbe.ports.join(",") === "0,0"')
    assert guest.locator('#touch-controls').bounding_box()['width'] <= 390
    guest.locator('#multiplayer').click()
    guest.get_by_role('button', name='Leave match').click()
    host.wait_for_function('document.querySelector("#network-status").textContent === "Waiting for Player 2"')
    assert not errors, errors
    print('XTR boots with bundled assets and shares WebRTC video and audio. All four fire buttons work on each local pad and on the guest pad.')


def verify_multiplayer_tip(page):
    tip = page.get_by_role('tooltip', name='Choose Multiplayer to invite a friend.')
    tip.wait_for(state='visible', timeout=45000)
    assert page.get_by_role('button', name='Multiplayer').get_attribute('aria-describedby') == 'multiplayer-tip'
    assert tip.evaluate("""tip => {
      const icon = document.getElementById('multiplayer').getBoundingClientRect();
      const box = tip.getBoundingClientRect();
      const arrow = getComputedStyle(tip, '::before');
      const pointerX = box.right - parseFloat(arrow.right) - parseFloat(arrow.width) / 2;
      return box.left >= 0 && box.right <= innerWidth && box.top >= icon.bottom &&
             Math.abs(pointerX - (icon.left + icon.width / 2)) < 1;
    }""")
    return tip


def verify_pad(page, host, index, player):
    for button in range(4):
        page.evaluate(f'xtrTestPads[{index}].buttons[{button}].pressed = true')
        ports = [0, 0]
        ports[player] = 16 << button
        host.wait_for_function('ports => window.xtrProbe.ports.join(",") === ports.join(",")', arg=ports)
        page.evaluate(f'xtrTestPads[{index}].buttons[{button}].pressed = false')
        host.wait_for_function('window.xtrProbe.ports.join(",") === "0,0"')


if __name__ == '__main__':
    main()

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


INPUT_MODULE = re.compile(r'/input\.js(?:\?|$)')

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
    parser.add_argument('--saves-only', action='store_true', help='run only the browser persistence checks')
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
            if not args.saves_only:
                verify_course_gamepad_cancel(browser, site, url)
                verify_four_local_pads(browser, site, url)
                verify_menu_pixels(browser, url)
                verify_menu_exits(browser, site, url)
                verify_no_linkup(browser, site, url)
            verify_remap(browser, site, url)
            verify_shoulder_remap(browser, site, url)
            verify_setup_save(browser, site, url)
            verify_display_save(browser, site, url)
            verify_lap_save(browser, site, url)
            if not args.saves_only:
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
    page.route(INPUT_MODULE, lambda route: route.fulfill(body=input_probe, content_type='text/javascript'))
    page.goto(url)
    page.get_by_role('button', name='Play XTR').click()
    page.wait_for_function("""window.xtrExitField >= 3470 ||
        (window.xtrExitField && document.querySelector('#game').hidden)""", timeout=45000)
    assert page.locator('#screen').is_visible(), page.locator('#launch-status').text_content()
    assert not page.evaluate('window.xtrExitStartedRace')
    page.close()
    print('Browser returned from player count, game type, and Cup and Single Race engine selection.')


def verify_course_gamepad_cancel(browser, site, url):
    # Enter Single Race the same way as the lap-record test. Then check a
    # pure gamepad route out of each screen against the original main menu.
    data = Path(__file__).resolve().parents[1] / 'tests/floating_city_record.input'
    prefix = {}
    for row in data.read_text().splitlines()[1:]:
        _, at, _, _, button, down = row.split()
        if int(at) <= 3408:
            prefix[at] = [{0: 0, 5: 13}[int(button)], int(down)]
    for confirm_track, cancel_button in ((False, 8), (True, 1)):
        tape = dict(prefix)
        if confirm_track:
            tape.update({'3580': [0, 1], '3588': [0, 0]})
        tape[str(3700 if confirm_track else 3600)] = [cancel_button, 1]
        # Holding the right face button must not confirm past the title.
        tape.update({'3820': [cancel_button, 0], '3850': [0, 1], '3858': [0, 0]})
        page = browser.new_page(viewport={'width': 480, 'height': 360})
        page.add_init_script(PAD_FIXTURE + FAST_CLOCK + "xtrAttachPad(2, 'standard', false);")
        input_probe = (site / 'input.js').read_text(encoding='utf8') + f"""
            const tape = {json.dumps(tape)}, sample = Controls.prototype.write;
            const probe = window.xtrBack = {{ field: 476, screens: {{}}, raced: false }};
            Controls.prototype.write = function(mod) {{
              const field = ++probe.field;
              if (tape[field]) {{
                const [button, down] = tape[field];
                xtrTestPads[2].buttons[button].pressed = !!down;
              }}
              sample.call(this, mod);
              probe.raced ||= !!mod._xtr_web_racing();
              if ([1900, 3500, 3595, 3800, 3950].includes(field)) {{
                const base = mod._xtr_web_draw(0);
                const bytes = mod.HEAPU8;
                const pitch = mod._xtr_web_pitch() * 4;
                let hash = 2166136261;
                for (let y = 0; y < mod._xtr_web_height(); y++) {{
                  const first = base + y * pitch, end = first + mod._xtr_web_width() * 4;
                  for (let i = first; i < end; i++) hash = Math.imul(hash ^ bytes[i], 16777619);
                }}
                probe.screens[field] = hash;
              }}
            }};
        """
        page.route(INPUT_MODULE, lambda route: route.fulfill(body=input_probe, content_type='text/javascript'))
        errors = []
        page.on('pageerror', lambda error: errors.append(str(error)))
        try:
            page.goto(url)
            page.get_by_role('button', name='Play XTR').click()
            page.wait_for_function('window.xtrBack?.field >= 3950', timeout=54000)
            record = page.evaluate('xtrBack')
            assert not errors and not record['raced'], (errors, record)
            screens = record['screens']
            assert screens['3500'] != screens['1900'], record
            assert (screens['3595'] != screens['3500']) == confirm_track, record
            assert screens['3800'] not in (screens['1900'], screens['3500'], screens['3595']), record
            assert screens['3950'] == screens['1900'], record
        finally:
            page.close()
    print('Gamepad Back/Select cancels the track picker and the right face button cancels the preview. Fire returns to Main Options.')


def replay_pad(page, site, name, until, *, standard_pad=False, select_for_escape=False):
    tape = {}
    data = Path(__file__).resolve().parents[1] / 'tests' / name
    for row in data.read_text().splitlines()[1:]:
        _, at, device, *args = row.split()
        if int(at) <= until:
            tape.setdefault(at, []).append([device, int(args[1]), int(args[-1])])
    mapping = 'standard' if standard_pad or select_for_escape else ''
    page.add_init_script(LOADER_PROBE + PAD_FIXTURE + FAST_CLOCK + f"""
        xtrAttachPad(2, {json.dumps(mapping)}, false);
        Object.defineProperty(crypto, 'getRandomValues', {{
          value: array => {{ array[0] = 0x585452; return array; }}
        }});
    """)
    input_probe = (site / 'input.js').read_text(encoding='utf8') + f"""
        const tape = {json.dumps(tape)};
        const sample = Controls.prototype.write;
        const buttons = {{0: 0, 1: 1, 8: 2, 9: 3, 10: 4, 11: 5}};
        const held = new Uint8Array(10);
        let field = 476;
        Controls.prototype.write = function (mod) {{
          const events = tape[++field];
          if (events) for (const [device, button, down] of events) {{
            const pad = window.xtrTestPads[2];
            if (device === 'K') {{
              if ({json.dumps(select_for_escape)}) pad.buttons[8].pressed = !!down;
              else window.dispatchEvent(new KeyboardEvent(down ? 'keydown' : 'keyup', {{ code: 'Escape' }}));
            }} else if (button >= 4 && button <= 7) {{
              held[button] = down;
              pad.axes[0] = held[7] - held[6];
              pad.axes[1] = held[5] - held[4];
            }} else pad.buttons[buttons[button]].pressed = !!down;
          }}
          sample.call(this, mod);
          window.xtrSaveTest = {{ field, mod, fs: mod.FS, racing: mod._xtr_web_racing() }};
        }};
    """
    page.route(INPUT_MODULE, lambda route: route.fulfill(body=input_probe, content_type='text/javascript'))


def verify_no_linkup(browser, site, url):
    page = browser.new_page(viewport={'width': 640, 'height': 512})
    replay_pad(page, site, 'main_menu_no_linkup.input', 2356)
    page.goto(url)
    page.get_by_role('button', name='Play XTR').click()
    page.wait_for_function('window.xtrSaveTest?.field >= 1900', timeout=45000)
    assert page.evaluate("""() => {
      const {mod, fs} = xtrSaveTest;
      const start = mod._xtr_web_draw(0), pitch = mod._xtr_web_pitch();
      const image = new Uint32Array(mod.HEAPU8.buffer, start, pitch * 256);
      const backdrop = fs.readFile('/game/art/menu.idx');
      const rgb = fs.readFile('/game/art/menu.rgb');
      for (let y = 4; y < 49; ++y) for (let x = 224; x < 288; ++x) {
        const i = 3 * backdrop[320 * y + x];
        const color = rgb[i] * 65536 + rgb[i + 1] * 256 + rgb[i + 2];
        if ((image[pitch * y + x] & 0xffffff) !== color) return false;
      }
      return true;
    }"""), 'Serial Link-Up button is visible'
    page.wait_for_function('window.xtrSaveTest?.field >= 2140')
    assert page.evaluate("xtrSaveTest.fs.analyzePath('/save/.laptimes').exists"), 'Down did not reach Save'
    page.wait_for_function('window.xtrSaveTest?.field >= 2380')
    assert page.evaluate("xtrSaveTest.fs.readFile('/save/.preferences')[5]") == 6, 'Up did not reach Setup'
    assert page.locator('#screen').is_visible()
    page.close()
    print('The serial Link-Up button is hidden. Navigation skips it in both directions.')


def verify_remap(browser, site, url):
    # Map two distinct face buttons, then cancel the next redefinition. Stop
    # before leaving Change Controls, well before the manual Save action.
    page = browser.new_page(viewport={'width': 390, 'height': 844}, is_mobile=True, has_touch=True)
    replay_pad(page, site, 'four_button_remap.input', 2846)
    page.goto(url)
    page.get_by_role('button', name='Play XTR').click()
    verify_multiplayer_tip(page)
    page.wait_for_function('window.xtrSaveTest?.field >= 2820', timeout=45000)
    progress = page.evaluate('window.xtrProgress')
    assert progress and 0 <= progress[0] < 100 and progress == sorted(progress) and progress[-1] == 100, progress[-12:]
    print(f'Gzip-compressed game data reports progress from {progress[0]}% through {progress[-1]}%.')
    read_bindings = "Array.from(xtrSaveTest.fs.readFile('/save/.controls').slice(0, 14))"
    expected = [1, 3, 0, 0, 0, 2, 4, 8, 1, 0, 0, 16, 0, 0]
    # A partially entered second map must not overwrite the first.
    assert page.evaluate(read_bindings) == expected
    page.wait_for_function('window.xtrSaveTest?.field >= 2848')
    assert page.evaluate(read_bindings) == expected
    page.reload()
    page.get_by_role('button', name='Play XTR').click()
    page.wait_for_function('window.xtrSaveTest?.field >= 510', timeout=30000)
    assert page.evaluate(read_bindings) == expected
    page.close()
    print('A completed four-button remap survives reload without Save or Quit. An incomplete or cancelled remap does not replace it.')


def verify_shoulder_remap(browser, site, url):
    page = browser.new_page(viewport={'width': 640, 'height': 512})
    replay_pad(page, site, 'shoulder_remap.input', 2706, standard_pad=True)
    page.goto(url)
    page.get_by_role('button', name='Play XTR').click()
    page.wait_for_function('window.xtrSaveTest?.field >= 2730', timeout=45000)
    read_map = "Array.from(xtrSaveTest.fs.readFile('/save/.controls').slice(0, 14))"
    expected = [1, 3, 0, 0, 0, 2, 4, 8, 0, 0, 0, 0, 1, 16]
    assert page.evaluate(read_map) == expected
    page.reload()
    page.get_by_role('button', name='Play XTR').click()
    page.wait_for_function('window.xtrSaveTest?.field >= 510', timeout=30000)
    assert page.evaluate(read_map) == expected
    page.close()
    print('Both shoulders can be bound independently in Change Controls and survive a reload.')


def verify_setup_save(browser, site, url):
    page = browser.new_page(viewport={'width': 400, 'height': 300})
    replay_pad(page, site, 'web_setup_autosave.input', 2876)
    page.goto(url)
    page.get_by_role('button', name='Play XTR').click()
    page.wait_for_function('window.xtrSaveTest?.field >= 2880', timeout=45000)
    read_setup = """() => {
      const fs = xtrSaveTest.fs;
      const prefs = fs.readFile('/save/.preferences');
      const extended = fs.readFile('/save/.extendedprefs');
      return [prefs[5], prefs[0x10] & 3, prefs[0x13], prefs[8], prefs[9], ...extended.slice(0, 3)];
    }"""
    settings = page.evaluate(read_setup)
    assert settings == [7, 1, 8, 0, 1, 1, 1, 1], settings
    page.reload()
    page.get_by_role('button', name='Play XTR').click()
    page.wait_for_function('window.xtrSaveTest?.field >= 510', timeout=30000)
    assert page.evaluate(read_setup) == settings
    page.close()
    print('Setup changes survive reload without Save or Quit. Browser autosave stays enabled.')


def verify_display_save(browser, site, url):
    page = browser.new_page(viewport={'width': 400, 'height': 300})
    replay_pad(page, site, 'web_pause_autosave.input', 6348, select_for_escape=True)
    page.goto(url)
    page.get_by_role('button', name='Play XTR').click()
    page.wait_for_function('window.xtrSaveTest?.field >= 6360', timeout=60000)
    assert page.evaluate('xtrSaveTest.racing'), 'Race is still paused, not exited'
    read_screen_prefs = "Array.from(xtrSaveTest.fs.readFile('/save/.scrprefs'))"
    profiles = page.evaluate(read_screen_prefs)
    assert len(profiles) == 1024
    assert profiles != page.evaluate("Array.from(xtrSaveTest.fs.readFile('/game/assets/.scrprefs'))")
    page.reload()
    page.get_by_role('button', name='Play XTR').click()
    page.wait_for_function('window.xtrSaveTest?.field >= 510', timeout=30000)
    assert page.evaluate(read_screen_prefs) == profiles
    page.close()
    print('Gamepad Select opens the pause menu. Changed display settings survive reload without exiting the race.')


def verify_lap_save(browser, site, url):
    page = browser.new_page(viewport={'width': 400, 'height': 300})
    replay_pad(page, site, 'floating_city_record.input', 13355)
    page.goto(url)
    page.get_by_role('button', name='Play XTR').click()
    page.wait_for_function('window.xtrSaveTest?.field >= 13280', timeout=120000)
    assert not page.evaluate("xtrSaveTest.fs.analyzePath('/save/.laptimes').exists"), 'Initials not yet confirmed'
    page.wait_for_function('window.xtrSaveTest?.field >= 13350', timeout=120000)
    read_record = """() => {
      const data = xtrSaveTest.fs.readFile('/save/.laptimes');
      for (let offset = 0; offset < data.length; offset += 38) {
        if (String.fromCharCode(...data.slice(offset, offset + 15)) === 'Floating_City_1')
          return [String.fromCharCode(...data.slice(offset + 32, offset + 35)), data[offset + 36] * 256 + data[offset + 37]];
      }
      return null;
    }"""
    record = page.evaluate(read_record)
    assert record == ['AAA', 2304], record
    page.reload()
    page.get_by_role('button', name='Play XTR').click()
    page.wait_for_function('window.xtrSaveTest?.field >= 510', timeout=30000)
    assert page.evaluate(read_record) == record
    page.close()
    print('Floating City 1 finished five laps and kept the 2304-tick record after reload without Save or Quit.')


def verify_four_local_pads(browser, site, url):
    # From a blank profile, press Start Game then choose the race. Each
    # player confirms on their own pad, with no adaptor or control setup.
    tape = {}
    for row in (Path(__file__).resolve().parents[1] / 'tests/four_local_gamepads.input').read_text().splitlines()[1:]:
        _, at, _, player, button, pressed = row.split()
        tape[at] = [int(player), {0: 0, 5: 13}[int(button)], int(pressed)]
    page = browser.new_page(viewport={'width': 800, 'height': 450})
    page.add_init_script(PAD_FIXTURE + FAST_CLOCK + """
        for (const id of [2, 5, 7, 11]) xtrAttachPad(id, 'standard', false);
        Object.defineProperty(crypto, 'getRandomValues', { value(a) { a[0] = 0x585452; return a; } });
    """)
    input_probe = (site / 'input.js').read_text(encoding='utf8') + f"""
        const tape = {json.dumps(tape)}, ids = [2, 5, 7, 11];
        const write = Controls.prototype.write;
        const probe = window.xtrFourPads = {{ field: 476, cars: {{}} }};
        let mapAddress;
        function carState(mod) {{
          const heap = mod.HEAPU8, ram = new DataView(heap.buffer);
          const controls = 0x877eea, roster = 0x8e1418 - controls, cars = 0x8e16da - controls;
          if (mapAddress === undefined) {{
            const stock = mod.FS.readFile('/game/assets/.controls');
            for (let i = heap.indexOf(stock[0]); i >= 0 && i + cars + 0xe2 * 4 < heap.length;
                 i = heap.indexOf(stock[0], i + 1)) {{
              if (ram.getUint16(i + roster) !== 4 || !stock.every((b, j) => heap[i + j] === b)) continue;
              if (mapAddress !== undefined) throw new Error('Ambiguous XTR race state');
              mapAddress = i;
            }}
            if (mapAddress === undefined) throw new Error('No four-player race with unchanged stock controls');
          }}
          return Array.from({{ length: 4 }}, (_, p) => {{
            const car = mapAddress + cars + p * 0xe2;
            return [ram.getInt16(car + 0x64), ram.getInt32(car + 0x6c), ram.getInt32(car + 0x70)];
          }});
        }}
        Controls.prototype.write = function(mod) {{
          const field = ++probe.field;
          if (tape[field]) {{
            const [player, button, pressed] = tape[field];
            xtrTestPads[ids[player]].buttons[button].pressed = !!pressed;
          }}
          if (field === 3550) xtrTestPads[ids[3]].buttons[12].pressed = true;
          // Sample before coasting cars can hit each other on the grid.
          if (field === 3566) xtrTestPads[ids[3]].buttons[12].pressed = false;
          if (field === 3570) xtrTestPads[ids[2]].buttons[12].pressed = true;
          write.call(this, mod);
          if (field === 2000) probe.idlePads = mod.HEAPU8[this.address + 122];
          if ([3540, 3566, 3586].includes(field)) {{
            if (!mod._xtr_web_racing()) throw new Error('Four-pad race did not start');
            probe.cars[field] = carState(mod);
          }}
        }};
    """
    page.route(INPUT_MODULE, lambda route: route.fulfill(body=input_probe, content_type='text/javascript'))
    errors = []
    page.on('pageerror', lambda error: errors.append(str(error)))
    try:
        page.goto(url)
        page.get_by_role('button', name='Play XTR').click()
        page.wait_for_function('xtrFourPads.field >= 3586', timeout=54000)
        assert not errors, errors
        record = page.evaluate('xtrFourPads')
        assert record['idlePads'] == 15, record
        start, fourth, third = (record['cars'][str(field)] for field in (3540, 3566, 3586))
        assert start[:3] == fourth[:3] and fourth[3][0] > 50 and start[3][1:] != fourth[3][1:], record
        assert fourth[:2] == third[:2] and third[2][0] > 50 and fourth[2][1:] != third[2][1:], record
    finally:
        page.close()
    print('Four local browser pads start a race without setup. Pads 3 and 4 drive their own cars.')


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
    host.route(INPUT_MODULE, lambda route: route.fulfill(body=input_probe, content_type='text/javascript'))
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
    verify_pad(host, host, 5, player=0, buttons=6)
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


def verify_pad(page, host, index, player, buttons=4):
    for button in range(buttons):
        page.evaluate(f'xtrTestPads[{index}].buttons[{button}].pressed = true')
        ports = [0, 0]
        ports[player] = 16 << button
        host.wait_for_function('ports => window.xtrProbe.ports.join(",") === ports.join(",")', arg=ports)
        page.evaluate(f'xtrTestPads[{index}].buttons[{button}].pressed = false')
        host.wait_for_function('window.xtrProbe.ports.join(",") === "0,0"')


if __name__ == '__main__':
    main()

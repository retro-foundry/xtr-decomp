// Browser code -> original libretro key ID -> the shared native raw key table.
const keyId = {
  ArrowUp: 273, ArrowDown: 274, ArrowRight: 275, ArrowLeft: 276,
  Space: 32, Enter: 13, Escape: 27, Tab: 9, Backspace: 8, Delete: 127, Insert: 277,
  ShiftRight: 303, ShiftLeft: 304, ControlRight: 305, ControlLeft: 306,
  AltRight: 307, AltLeft: 308, MetaRight: 309, MetaLeft: 310,
  Backslash: 92, BracketLeft: 91, BracketRight: 93, Semicolon: 59, Quote: 35,
  Comma: 44, Period: 46, Slash: 47, NumpadDecimal: 266, NumpadDivide: 267,
  NumpadMultiply: 268, NumpadSubtract: 269, NumpadAdd: 270, NumpadEnter: 271,
};
for (let i = 0; i < 26; i++) keyId['Key' + String.fromCharCode(65 + i)] = 97 + i;
for (let i = 0; i < 10; i++) {
  keyId['Digit' + i] = 48 + i;
  keyId['Numpad' + i] = 256 + i;
  keyId['F' + (i + 1)] = 282 + i;
}
const navBit = { ArrowUp: 1, ArrowDown: 2, ArrowLeft: 4, ArrowRight: 8, Space: 16, Enter: 16,
                 Escape: 32, Insert: 64 };
const padPorts = [1, 0, 2, 3];
const padPause = 128; // XTR_INPUT_PAUSE in src/control_editor.h, navigation only.

function usablePad(pad) {
  return pad && pad.connected !== false &&
    (pad.mapping === 'standard' || (!pad.mapping && pad.axes.length >= 2 && pad.buttons.length >= 4));
}

function padBits(pad) {
  let mask = 0;
  // Browser-standard pads put the D-pad at 12–15. Unmapped USB four-button
  // pads use their first two axes for directions and buttons 0–3 for Fire.
  if (pad.mapping === 'standard')
    for (let i = 0; i < 4; i++) if (pad.buttons[12 + i]?.pressed) mask |= 1 << i;
  for (let i = 0; i < 6; i++) if (pad.buttons[i]?.pressed) mask |= 16 << i;
  if (pad.axes[1] < -.49) mask |= 1;
  if (pad.axes[1] > .49) mask |= 2;
  if (pad.axes[0] < -.49) mask |= 4;
  if (pad.axes[0] > .49) mask |= 8;
  return mask;
}

export class Controls {
  constructor({ active, guest, send, focus, remote }) {
    Object.assign(this, { active, guest, send, focus, remote });
    this.held = new Set();
    this.pointers = new Map();
    this.raw = new Uint8Array(112);
    this.rawByCode = Object.create(null);
    this.ports = new Uint16Array(4);
    this.padSlots = new Int32Array(4).fill(-1);
    this.scanPads = true;
    this.edge = this.pending = this.guestPad = this.lastSent = 0;
    this.touchButtons = document.querySelectorAll('[data-mask]');
    const scan = () => { this.scanPads = true; };
    window.addEventListener('focus', scan);
    window.addEventListener('gamepadconnected', scan);
    window.addEventListener('gamepaddisconnected', ({ gamepad }) => {
      const slot = this.padSlots.indexOf(gamepad.index);
      if (slot >= 0) this.padSlots[slot] = -1;
      scan();
    });
    window.addEventListener('keydown', event => this.key(event, true));
    window.addEventListener('keyup', event => this.key(event, false));
    for (const button of this.touchButtons) {
      button.onpointerdown = event => {
        if (!this.active() || event.button !== 0) return;
        event.preventDefault();
        this.focus();
        button.setPointerCapture(event.pointerId);
        const bit = Number(button.dataset.mask);
        this.pointers.set(event.pointerId, bit);
        button.setAttribute('aria-pressed', 'true');
        this.press(bit);
      };
      const release = event => {
        if (!this.pointers.delete(event.pointerId)) return;
        if (!(this.touchMask() & Number(button.dataset.mask))) button.removeAttribute('aria-pressed');
        this.sendGuest();
      };
      button.onpointerup = button.onpointercancel = button.onlostpointercapture = release;
    }
  }

  bind(mod) {
    this.address = mod._xtr_web_input();
    for (const code in keyId) this.rawByCode[code] = mod._xtr_web_raw_key(keyId[code]);
  }

  key(event, down) {
    const code = event.code;
    if (!this.active() || (!navBit[code] && (!keyId[code] || this.guest)) ||
        (down && (event.ctrlKey || event.metaKey) && code !== 'ControlLeft' && code !== 'ControlRight')) return;
    if (down && event.target instanceof HTMLElement && !event.target.matches('canvas, video, body')) return;
    event.preventDefault();
    if (down) {
      if (this.held.has(code)) return;
      this.held.add(code);
      this.edge ||= this.rawByCode[code] || 0;
      this.press(navBit[code] || 0);
    } else if (this.held.delete(code)) {
      this.sendGuest();
    }
  }

  press(bit) {
    this.pending |= bit;
    this.sendGuest();
  }

  touchMask() {
    let mask = 0;
    for (const bit of this.pointers.values()) mask |= bit;
    return mask;
  }

  heldMask() {
    let mask = this.touchMask();
    for (const code of this.held) mask |= navBit[code] || 0;
    return mask;
  }

  sendGuest() {
    if (!this.guest) return;
    const mask = (this.heldMask() & 31) | this.guestPad;
    if (this.lastSent === mask) return;
    this.lastSent = mask;
    this.send(mask);
  }

  pollPads() {
    this.ports.fill(0);
    this.padPause = this.connectedPorts = 0;
    if (!this.scanPads || document.hidden) return;
    this.scanPads = false;
    let pads;
    try { pads = navigator.getGamepads?.(); } catch { /* Embeds may block the API. */ }
    if (!pads) return;
    for (let i = 0; i < this.padSlots.length; i++) {
      if (!usablePad(pads[this.padSlots[i]])) this.padSlots[i] = -1;
    }
    for (let i = 0, next = this.padSlots.indexOf(-1); i < pads.length && next >= 0; i++) {
      if (usablePad(pads[i]) && !this.padSlots.includes(i)) {
        this.padSlots[next] = i;
        next = this.padSlots.indexOf(-1);
      }
    }
    for (let i = 0; i < this.padSlots.length; i++) {
      if (this.padSlots[i] < 0) continue;
      this.scanPads = true;
      const pad = pads[this.padSlots[i]];
      this.ports[padPorts[i]] = padBits(pad);
      this.connectedPorts |= 1 << padPorts[i];
      // Standard-mapping button 8 is Back/Select. Do not add it to the
      // driving bits (which are also sent to the host in multiplayer).
      if (!this.guest && pad.mapping === 'standard' && pad.buttons[8]?.pressed)
        this.padPause = padPause;
    }
  }

  pollGuest() {
    this.pollPads();
    this.guestPad = 0;
    if (!document.hidden)
      for (let i = 0; i < this.padSlots.length; i++) {
        if (this.padSlots[i] < 0) continue;
        this.guestPad = this.ports[padPorts[i]];
        break;
      }
    this.sendGuest();
  }

  write(mod) {
    this.pollPads();
    const at = this.address;
    const nav = this.heldMask() | this.pending | this.padPause;
    this.raw.fill(0);
    for (const code of this.held) this.raw[this.rawByCode[code]] = 1;
    const remote = this.remote();
    mod.HEAPU8.set(this.raw, at + 8);
    mod.HEAP16[at / 2] = remote < 0 ? this.ports[0] : remote;
    mod.HEAP16[at / 2 + 1] = this.ports[1] | (nav & 31);
    mod.HEAP16[at / 2 + 2] = this.ports[2];
    mod.HEAP16[at / 2 + 3] = this.ports[3];
    mod.HEAPU8[at + 120] = this.edge;
    mod.HEAPU8[at + 121] = nav | (this.ports[1] & 31);
    mod.HEAPU8[at + 122] = remote < 0 ? this.connectedPorts : this.connectedPorts & ~1;
    this.pending = this.edge = 0;
  }

  clear() {
    this.held.clear();
    this.pointers.clear();
    this.pending = this.edge = this.guestPad = 0;
    for (const button of this.touchButtons) button.removeAttribute('aria-pressed');
    this.sendGuest();
  }
}

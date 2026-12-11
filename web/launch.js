import { openDisplay } from './display.js?v=6';
import { Controls } from './input.js?v=3';
import { Netplay, newRoom, validRoom } from './netplay.js';

const byId = id => document.getElementById(id);
const launcher = byId('launcher');
const game = byId('game');
const display = game.querySelector('.display');
const canvas = byId('screen');
const video = byId('remote-video');
const play = byId('play');
const launchStatus = byId('launch-status');
const volume = byId('game-volume');
const networkStatus = byId('network-status');
const host = byId('host-match');
const leave = byId('leave-match');
const inviteRow = byId('invite-row');
const inviteLink = byId('invite-link');
const tip = byId('multiplayer-tip');
const toolbar = game.querySelector('.toolbar');
const touch = byId('touch-controls');
const touchToggle = byId('touch-toggle');
const options = byId('options');
const multiplayer = byId('multiplayer');
const params = new URLSearchParams(location.search);
const guest = params.get('join') === '1';
const room = params.get('room');
const signalBase = document.querySelector('meta[name="xtr-signaling"]').content || location.origin;
const defaultStatus = 'Share your race and let a friend play as Player 2.';
const fieldMs = 20;
const finePointer = matchMedia('(any-pointer: fine)');
const touchPointer = matchMedia('(any-pointer: coarse)');

let mod, audio, gain, pcm, remoteAudio, draw, network, frameRequest, tipTimer;
let active = false, remoteMask = 0, remotePulse = 0, graphicsLost = false;
let previous = 0, elapsed = 0, drawDirty = true, layoutDirty = true;
let outputWidth = 0, outputHeight = 0, raceWidth = 0, raceHeight = 0, lastRacing;
let pcmAddress = 0, pcmLength = 0;
const availablePCM = [];
const focusGame = () => (guest ? video : canvas).focus({ preventScroll: true });
const controls = new Controls({
  active: () => active, guest, focus: focusGame, send: mask => network?.sendInput(mask),
  remote: () => {
    if (network?.dc?.readyState !== 'open') return -1;
    const mask = remoteMask | remotePulse;
    remotePulse = 0;
    return mask;
  },
});

function readSetting(key) {
  try { return localStorage.getItem('xtr:' + key); } catch { return null; }
}

function saveSetting(key, value) {
  try { localStorage.setItem('xtr:' + key, value); } catch { /* Private storage is optional. */ }
}

volume.value = readSetting('volume') ?? '0';
function setGain() {
  if (gain) gain.gain.setTargetAtTime(Number(volume.value) / 100, audio.currentTime, .012);
}
volume.oninput = () => {
  setGain();
  saveSetting('volume', volume.value);
};

function setTouch() {
  const saved = readSetting('touch');
  touchToggle.checked = saved === null ? touchPointer.matches && !finePointer.matches : saved === 'true';
  touch.hidden = !active || !touchToggle.checked;
}
touchPointer.onchange = finePointer.onchange = setTouch;
touchToggle.onchange = () => {
  saveSetting('touch', touchToggle.checked);
  controls.clear();
  setTouch();
  focusGame();
};

function positionMultiplayerTip() {
  if (tip.hidden) return;
  const dock = toolbar.getBoundingClientRect();
  const button = multiplayer.getBoundingClientRect();
  tip.style.setProperty('--tip-top', `${button.bottom - dock.top + 9}px`);
  tip.style.setProperty('--tip-arrow-end', `${dock.right - button.left - button.width / 2}px`);
}

function hideMultiplayerTip() {
  clearTimeout(tipTimer);
  tip.hidden = true;
  multiplayer.removeAttribute('aria-describedby');
}

function showMultiplayerTip() {
  clearTimeout(tipTimer);
  tip.hidden = false;
  multiplayer.setAttribute('aria-describedby', tip.id);
  positionMultiplayerTip();
  tipTimer = setTimeout(hideMultiplayerTip, 10000);
}

function showPanel(button) {
  hideMultiplayerTip();
  for (const control of [options, multiplayer]) {
    const shown = control === button;
    byId(control.getAttribute('aria-controls')).hidden = !shown;
    control.setAttribute('aria-expanded', shown);
  }
}
for (const button of [options, multiplayer]) {
  button.onclick = () => {
    controls.clear();
    showPanel(button.getAttribute('aria-expanded') === 'true' ? null : button);
  };
}
display.onpointerdown = () => { showPanel(); focusGame(); };
game.addEventListener('pointerdown', event => {
  if (!toolbar.contains(event.target) || event.target === volume) hideMultiplayerTip();
});
game.addEventListener('keydown', event => {
  if (event.code === 'Escape' || event.target === canvas) hideMultiplayerTip();
});
new ResizeObserver(positionMultiplayerTip).observe(toolbar);

const fullscreen = byId('fullscreen');
fullscreen.disabled = !document.fullscreenEnabled;
fullscreen.onclick = async () => {
  try {
    if (document.fullscreenElement) await document.exitFullscreen();
    else await game.requestFullscreen();
    showPanel();
    focusGame();
  } catch {
    fullscreen.textContent = 'Fullscreen unavailable';
  }
};
document.addEventListener('fullscreenchange', () => {
  fullscreen.textContent = document.fullscreenElement ? 'Exit fullscreen' : 'Fullscreen';
  layoutDirty = true;
});
new ResizeObserver(() => { layoutDirty = true; }).observe(display);
window.addEventListener('resize', () => { layoutDirty = true; });

async function startAudio() {
  audio = new AudioContext(guest ? undefined : { sampleRate: 48000, latencyHint: 'interactive' });
  gain = audio.createGain();
  gain.gain.value = Number(volume.value) / 100;
  gain.connect(audio.destination);
  await audio.resume();
  if (guest) return;
  await audio.audioWorklet.addModule(new URL('pcm-worklet.js', import.meta.url));
  pcm = new AudioWorkletNode(audio, 'xtr-pcm', { numberOfInputs: 0, outputChannelCount: [2] });
  pcm.port.onmessage = ({ data }) => { availablePCM.push(new Int16Array(data)); };
  pcm.connect(gain);
}

function flushAudio() { pcm?.port.postMessage(null); }
function supplyAudio() {
  const block = availablePCM.pop();
  if (!block) return;
  const heap = mod.HEAP16;
  for (let i = 0; i < pcmLength; i++) block[i] = heap[pcmAddress + i];
  const buffer = block.buffer;
  pcm.port.postMessage(buffer, [buffer]);
}

async function mountSaves(fs) {
  fs.mkdir('/save');
  try {
    fs.mount(fs.filesystems.IDBFS, { autoPersist: true }, '/save');
    await new Promise((resolve, reject) => fs.syncfs(true, error => error ? reject(error) : resolve()));
  } catch (error) {
    if (fs.isMountpoint(fs.lookupPath('/save', { follow_mount: false }).node)) fs.unmount('/save');
    console.warn('XTR: browser saves are only available for this session', error);
  }
}

function errorText(message) {
  return mod?.UTF8ToString(mod._xtr_web_error()) || message;
}

function pixelDensity(width, height) {
  return Math.min(devicePixelRatio, 1920 / width, 1080 / height);
}

function layout(racing) {
  const viewportWidth = Math.max(1, display.clientWidth);
  const viewportHeight = Math.max(1, display.clientHeight);
  const cssHeight = Math.max(1, Math.min(viewportHeight, Math.round(viewportWidth * 256 / 320)));
  const raceDensity = pixelDensity(viewportWidth, cssHeight);
  const raceOutputWidth = Math.max(1, Math.round(viewportWidth * raceDensity));
  const raceOutputHeight = Math.max(1, Math.round(cssHeight * raceDensity));

  // Prepare the race canvas before the menu tick that starts the race.
  // Otherwise that tick paints the first race frame at the menu width.
  const scale = Math.max(1, 320 / raceOutputWidth, 256 / raceOutputHeight);
  const columns = Math.round(raceOutputWidth * scale);
  const rows = Math.round(raceOutputHeight * scale);
  if (columns !== raceWidth || rows !== raceHeight) {
    if (!mod._xtr_web_resize(columns, rows)) throw new Error(errorText('Cannot resize XTR.'));
    raceWidth = columns;
    raceHeight = rows;
  }
  const cssWidth = racing ? viewportWidth : Math.min(viewportWidth, Math.round(viewportHeight * 320 / 256));
  const density = racing ? raceDensity : pixelDensity(cssWidth, cssHeight);
  outputWidth = Math.max(1, Math.round(cssWidth * density));
  outputHeight = Math.max(1, Math.round(cssHeight * density));
  canvas.style.width = cssWidth + 'px';
  canvas.style.height = cssHeight + 'px';
}

function frame(now) {
  if (!active) return;
  try {
    if (guest) {
      controls.pollGuest();
    } else if (!document.hidden) {
      elapsed += previous ? Math.min(now - previous, 4 * fieldMs) : fieldMs;
      previous = now;
      const mode = mod._xtr_web_racing();
      if (layoutDirty) {
        layout(mode);
        layoutDirty = false;
        drawDirty = true;
      }
      let stepped = false;
      while (elapsed >= fieldMs) {
        elapsed -= fieldMs;
        controls.write(mod);
        const step = mod._xtr_web_tick();
        if (step < 0) throw new Error(errorText('XTR could not advance the game.'));
        if (step === 0) { finish('Game closed.'); return; }
        if (pcm) supplyAudio();
        stepped = true;
      }
      const racing = mod._xtr_web_racing();
      if (racing !== lastRacing) {
        layout(racing);
        drawDirty = true;
        lastRacing = racing;
      }
      if (!graphicsLost && (drawDirty || stepped || racing)) {
        const pixels = mod._xtr_web_draw(Math.round(65536 * elapsed / fieldMs));
        if (!pixels) throw new Error(errorText('XTR could not compose the frame.'));
        draw(mod.HEAPU8, pixels, mod._xtr_web_width(), mod._xtr_web_height(),
             mod._xtr_web_pitch(), outputWidth, outputHeight, !racing);
        drawDirty = false;
      }
    }
    frameRequest = requestAnimationFrame(frame);
  } catch (error) {
    finish(error.message);
  }
}

function activate() {
  active = true;
  setTouch();
  layoutDirty = drawDirty = true;
  previous = elapsed = 0;
  frameRequest = requestAnimationFrame(frame);
  focusGame();
}

function showGame() {
  canvas.hidden = guest;
  video.hidden = !guest;
  launcher.hidden = true;
  game.hidden = false;
}

function releaseRemote() { remoteMask = remotePulse = 0; }
function stopHosting(message = defaultStatus) {
  network?.close();
  network = undefined;
  releaseRemote();
  networkStatus.textContent = message;
  inviteRow.hidden = leave.hidden = true;
  host.hidden = false;
}

function finish(message) {
  active = false;
  cancelAnimationFrame(frameRequest);
  controls.clear();
  stopHosting();
  showPanel();
  video.srcObject = null;
  byId('remote-audio').srcObject = null;
  remoteAudio = null;
  if (pcm) pcm.port.onmessage = null;
  audio?.close().catch(() => {});
  pcm = audio = gain = undefined;
  availablePCM.length = 0;
  mod?._xtr_web_close();
  game.hidden = true;
  launcher.hidden = false;
  play.disabled = false;
  launchStatus.textContent = message;
}

function captureGame() {
  if (!canvas.captureStream) throw new Error('This browser cannot share the game canvas.');
  const stream = canvas.captureStream(60);
  let audioDestination;
  const source = pcm;
  if (source) {
    audioDestination = audio.createMediaStreamDestination();
    source.connect(audioDestination);
    stream.addTrack(audioDestination.stream.getAudioTracks()[0]);
  }
  return {
    stream,
    stop() {
      for (const track of stream.getTracks()) track.stop();
      if (audioDestination) source.disconnect(audioDestination);
    },
  };
}

host.onclick = () => {
  if (!active || network || guest) return;
  if (!window.RTCPeerConnection || !crypto.randomUUID) {
    networkStatus.textContent = 'Multiplayer requires WebRTC on an HTTPS or localhost page.';
    return;
  }
  audio?.resume().catch(() => {});
  const room = newRoom();
  const url = new URL(location.pathname, location.origin);
  url.search = new URLSearchParams({ join: '1', room });
  inviteLink.value = url.href;
  byId('copy-invite').textContent = 'Copy';
  host.hidden = true;
  leave.hidden = false;
  networkStatus.textContent = 'Creating invite…';
  network = new Netplay({
    base: signalBase, role: 'host', room, capture: captureGame,
    ready: () => { inviteRow.hidden = false; networkStatus.textContent = 'Waiting for Player 2'; },
    status: message => { networkStatus.textContent = message; },
    connected: focusGame,
    receive: mask => { remoteMask = mask; remotePulse |= mask; },
    release: releaseRemote,
    failed: stopHosting,
  });
  network.start();
};

leave.onclick = () => guest ? location.replace(location.pathname) : stopHosting();
byId('copy-invite').onclick = async () => {
  try {
    await navigator.clipboard.writeText(inviteLink.value);
    byId('copy-invite').textContent = 'Copied';
  } catch {
    inviteLink.select();
    byId('copy-invite').textContent = 'Select and copy';
  }
};

async function joinGame() {
  if (!window.RTCPeerConnection || !crypto.randomUUID) {
    throw new Error('Multiplayer requires WebRTC on an HTTPS or localhost page.');
  }
  await startAudio().catch(error => console.warn('XTR: guest audio unavailable', error));
  showGame();
  showPanel(multiplayer);
  host.hidden = byId('network-help').hidden = true;
  leave.hidden = false;
  leave.textContent = 'Leave match';
  networkStatus.textContent = 'Joining match…';
  network = new Netplay({
    base: signalBase, role: 'guest', room,
    status: message => { networkStatus.textContent = message; },
    connected: () => { showPanel(); activate(); },
    track: track => {
      const stream = new MediaStream([track]);
      if (track.kind === 'video') {
        video.srcObject = stream;
        video.play().catch(() => { video.controls = true; });
      } else if (gain) {
        remoteAudio = audio.createMediaStreamSource(stream);
        remoteAudio.connect(gain);
        // Chromium requires a media element consuming the remote audio track.
        const sink = byId('remote-audio');
        sink.srcObject = stream;
        sink.play().catch(() => {});
      }
    },
    release: () => controls.clear(),
    failed: finish,
  });
  network.start();
}

async function launchGame() {
  const audioReady = startAudio().catch(error => console.warn('XTR: audio unavailable', error));
  if (!mod) {
    const version = new URL(import.meta.url).search;
    const { default: createModule } = await import('./xtr-game.js' + version);
    let assetBytes = 0;
    mod = await createModule({
      // The data has its own revision so a code-only update can reuse it.
      // A new asset pack must never use offsets from an old cached pack.
      locateFile: (file, prefix) => prefix + file +
        (file === 'xtr-game.data' ? '?v=tracks-2' : file.endsWith('.wasm') ? version : ''),
      getPreloadedPackage: (_file, size) => {
        // The reader counts decoded bytes, but a compressed response's
        // Content-Length counts wire bytes. Use the built bundle's size.
        assetBytes = size;
      },
      setStatus: message => {
        const transfer = /^Downloading data\.\.\. \((\d+)\/\d+\)$/.exec(message);
        launchStatus.textContent = transfer && assetBytes > 0 ?
          `Loading game assets… ${Math.min(100, Math.floor(100 * Number(transfer[1]) / assetBytes))}%` : 'Loading XTR…';
      },
    });
    await mountSaves(mod.FS);
  }
  const seed = crypto.getRandomValues(new Uint32Array(1))[0];
  if (!mod._xtr_web_open(seed)) throw new Error(errorText('Could not start XTR.'));
  await audioReady;
  pcmAddress = mod._xtr_web_pcm() / 2;
  pcmLength = mod._xtr_web_pcm_samples();
  if (pcm && audio.sampleRate === mod._xtr_web_rate()) {
    for (let i = 0; i < 8; i++) availablePCM.push(new Int16Array(pcmLength));
  } else if (pcm) {
    console.warn('XTR: this device could not open a 48 kHz playback stream');
  }
  controls.bind(mod);
  draw ||= openDisplay(canvas);
  raceWidth = raceHeight = 0;
  lastRacing = undefined;
  networkStatus.textContent = defaultStatus;
  showGame();
  activate();
  showMultiplayerTip();
}

canvas.addEventListener('webglcontextlost', event => {
  event.preventDefault();
  graphicsLost = true;
});
canvas.addEventListener('webglcontextrestored', () => {
  try {
    draw = openDisplay(canvas);
    graphicsLost = false;
    drawDirty = true;
  } catch (error) { finish(error.message); }
});
window.addEventListener('blur', () => controls.clear());
document.addEventListener('visibilitychange', () => {
  controls.clear();
  releaseRemote();
  previous = elapsed = 0;
  if (document.hidden) flushAudio();
});
window.addEventListener('pagehide', () => { controls.clear(); network?.close(); });

if (guest) {
  play.textContent = 'Join match';
  byId('launch-help').textContent = 'Join a friend’s race as Player 2. No game download is needed.';
  if (!validRoom(room)) {
    play.disabled = true;
    launchStatus.textContent = 'This XTR invite link is invalid.';
  }
  byId('touch-controls').querySelector('[data-mask="32"]').hidden = true;
}
play.onclick = async () => {
  play.disabled = true;
  launchStatus.textContent = guest ? 'Joining match…' : 'Loading XTR…';
  try {
    if (guest) await joinGame();
    else await launchGame();
  } catch (error) { finish(error.message); }
};

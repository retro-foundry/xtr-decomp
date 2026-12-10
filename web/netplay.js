// Stunt Car Remake's Tiny Signal protocol. Only the host runs XTR.
const iceServers = [
  { urls: 'stun:stun.l.google.com:19302' },
  { urls: 'stun:stun1.l.google.com:19302' },
];
export const validRoom = room => /^xtr-[a-f0-9]{32}$/.test(room ?? '');
export const newRoom = () => 'xtr-' + crypto.randomUUID().replaceAll('-', '');

export class Netplay {
  constructor({ base, role, room, status, ready, connected, receive, release, capture, track, failed }) {
    Object.assign(this, { base, role, room, status, ready, connected, receive, release, capture, track, failed });
    this.peer = crypto.randomUUID();
    this.abort = new AbortController();
    this.candidates = [];
  }

  async start() {
    const signal = this.abort.signal;
    const timeout = setTimeout(() => this.fail(new Error('Signaling did not respond.')), 12000);
    signal.addEventListener('abort', () => clearTimeout(timeout), { once: true });
    try {
      const response = await fetch(new URL('/session', this.base), {
        method: 'POST', headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ room: this.room, peer: this.peer }), signal,
      });
      if (!response.ok) throw new Error(`Signaling rejected this page (HTTP ${response.status}).`);
      const { wsUrl } = await response.json();
      if (signal.aborted) return;
      const ws = this.ws = new WebSocket(wsUrl);
      ws.onclose = () => this.fail(new Error('Signaling connection closed.'));
      ws.onerror = () => this.fail(new Error('Cannot connect to the signaling server.'));
      let messages = Promise.resolve();
      ws.onmessage = ({ data }) => {
        // Keep SDP and ICE operations in WebSocket order even when they await.
        messages = messages.then(async () => {
          if (!signal.aborted) await this.signal(JSON.parse(data), timeout);
        }).catch(error => this.fail(error));
      };
    } catch (error) {
      this.fail(error);
    }
  }

  sendSignal(type, payload) {
    if (this.ws?.readyState !== WebSocket.OPEN) throw new Error('Signaling connection is not open.');
    this.ws.send(JSON.stringify({ type, to: this.remote, payload }));
  }

  openPeer() {
    const pc = this.pc = new RTCPeerConnection({ iceServers });
    pc.onicecandidate = ({ candidate }) => {
      if (!candidate || this.pc !== pc) return;
      try { this.sendSignal('ice', candidate); } catch (error) { this.fail(error); }
    };
    pc.onconnectionstatechange = () => {
      if (this.pc !== pc) return;
      if (pc.connectionState === 'failed') {
        this.fail(new Error('The peers could not connect directly.'));
      } else if (pc.connectionState === 'disconnected') {
        this.release?.();
        this.status('Connection interrupted…');
      } else if (pc.connectionState === 'connected' && this.dc?.readyState === 'open') {
        this.status(this.role === 'host' ? 'Player 2 connected' : 'Connected as Player 2');
      }
    };
    return pc;
  }

  openChannel(channel) {
    const dc = this.dc = channel;
    dc.binaryType = 'arraybuffer';
    dc.onopen = () => {
      if (this.dc !== dc) return;
      this.status(this.role === 'host' ? 'Player 2 connected' : 'Connected as Player 2');
      this.connected?.();
    };
    dc.onclose = () => {
      if (this.dc !== dc) return;
      this.release?.();
      if (this.role === 'guest') this.fail(new Error('The host disconnected.'));
      else this.status('Player 2 disconnected');
    };
    if (this.role === 'host') {
      dc.onmessage = ({ data }) => {
        if (this.dc !== dc || !(data instanceof ArrayBuffer)) return;
        if (data.byteLength !== 1 && data.byteLength !== 2) return;
        const bytes = new Uint8Array(data);
        const mask = data.byteLength === 1 ? bytes[0] : bytes[0] | (bytes[1] << 8);
        if (mask <= (data.byteLength === 1 ? 31 : 0x3ff)) this.receive(mask);
      };
    }
  }

  sendInput(mask) {
    if (this.role !== 'guest' || this.dc?.readyState !== 'open') return;
    if (this.dc.bufferedAmount > 1024) {
      this.fail(new Error('The input connection cannot keep up.'));
      return;
    }
    // Retain the original one-byte keyboard/touch packets. Extended packets
    // carry the complete native pad mask, including independently bound Fire.
    const packet = mask <= 31 ? Uint8Array.of(mask) : Uint8Array.of(mask & 255, mask >> 8);
    try { this.dc.send(packet); } catch (error) { this.fail(error); }
  }

  async setRemote(description) {
    const pc = this.pc;
    await pc.setRemoteDescription(description);
    if (this.pc !== pc) return;
    for (const candidate of this.candidates.splice(0)) await pc.addIceCandidate(candidate);
  }

  async signal(msg, timeout) {
    if (msg.type === 'welcome') {
      clearTimeout(timeout);
      if (msg.role !== this.role) {
        throw new Error(this.role === 'guest' ? 'The host is no longer in this room.' : 'Cannot claim this room.');
      }
      this.ready?.();
      if (this.role === 'guest') this.remote = msg.peers.find(peer => peer !== this.peer);
    } else if (msg.type === 'peers') {
      const other = msg.peers.find(peer => peer !== this.peer);
      if (this.role === 'host') {
        if (other === this.remote) return;
        this.closePeer();
        this.remote = other;
        if (!other) {
          this.status('Waiting for Player 2');
          return;
        }
        this.status('Connecting Player 2…');
        const pc = this.openPeer();
        this.media = this.capture();
        const { stream } = this.media;
        for (const track of stream.getTracks()) pc.addTrack(track, stream);
        this.openChannel(pc.createDataChannel('inputs'));
        await pc.setLocalDescription(await pc.createOffer());
        if (this.pc === pc) this.sendSignal('offer', pc.localDescription);
      } else if (other !== this.remote) {
        throw new Error('The host is no longer in this room.');
      }
    } else if (msg.type === 'error') {
      if (msg.error !== 'peer not found') throw new Error(`Signaling error: ${msg.error}`);
    } else if (msg.from === this.remote && this.remote) {
      if (msg.type === 'offer' && this.role === 'guest') {
        const pc = this.openPeer();
        pc.ontrack = ({ track }) => { if (this.pc === pc) this.track(track); };
        pc.ondatachannel = ({ channel }) => {
          if (this.pc === pc && channel.label === 'inputs') this.openChannel(channel);
        };
        await this.setRemote(msg.payload);
        await pc.setLocalDescription(await pc.createAnswer());
        if (this.pc === pc) this.sendSignal('answer', pc.localDescription);
      } else if (msg.type === 'answer' && this.role === 'host') {
        await this.setRemote(msg.payload);
      } else if (msg.type === 'ice' && msg.payload) {
        if (this.pc?.remoteDescription) await this.pc.addIceCandidate(msg.payload);
        else this.candidates.push(msg.payload);
      }
    }
  }

  closePeer() {
    const pc = this.pc;
    this.pc = this.dc = undefined;
    pc?.close();
    this.candidates.length = 0;
    this.media?.stop();
    this.media = undefined;
    this.release?.();
  }

  close() {
    this.abort.abort();
    this.closePeer();
    this.ws?.close();
  }

  fail(error) {
    if (this.abort.signal.aborted) return;
    this.close();
    this.failed(error.message);
  }
}

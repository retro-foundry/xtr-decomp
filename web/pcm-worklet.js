// The main thread and worklet exchange a fixed pool of PCM blocks. Audio blocks
// are generated at 50 Hz even when this device presents at a different rate.
class XtrPCM extends AudioWorkletProcessor {
  constructor() {
    super();
    this.blocks = new Array(6);
    this.first = this.count = this.offset = 0;
    this.playing = false;
    this.port.onmessage = ({ data }) => {
      if (!data) {
        while (this.count) this.pop();
        this.playing = false;
      } else {
        if (this.count === this.blocks.length) this.pop();
        this.blocks[(this.first + this.count++) % this.blocks.length] = new Int16Array(data);
      }
    };
  }

  pop() {
    const buffer = this.blocks[this.first].buffer;
    this.port.postMessage(buffer, [buffer]);
    this.blocks[this.first] = undefined;
    this.first = (this.first + 1) % this.blocks.length;
    this.count--;
    this.offset = 0;
  }

  process(_, outputs) {
    const [left, right] = outputs[0];
    if (this.count >= 2) this.playing = true;
    if (this.playing) {
      for (let i = 0; i < left.length && this.count; i++) {
        const block = this.blocks[this.first];
        left[i] = block[this.offset++] / 32768;
        right[i] = block[this.offset++] / 32768;
        if (this.offset === block.length) this.pop();
      }
      if (!this.count) this.playing = false;
    }
    return true;
  }
}

registerProcessor('xtr-pcm', XtrPCM);

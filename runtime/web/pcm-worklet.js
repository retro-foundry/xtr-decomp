// The producer port transfers interleaved signed 16-bit stereo buffers at the
// context's sample rate. Boolean messages report pause and resume, and the
// worklet replies with a pacing correction in microseconds per delivery.
class AmigaPcmWorklet extends AudioWorkletProcessor {
  constructor(options) {
    super();
    const {
      leadMs = 15, reservePaddingMs = 0, reserveFloorMs = 3, maxReserveMs = 125,
    } = options?.processorOptions ?? {};
    this.queue = [];
    this.offset = 0;
    this.available = 0;
    this.maxReserveFrames = Math.floor(sampleRate * maxReserveMs / 1000);
    // Leave headroom for the first two field deliveries to reach the worklet.
    this.leadingFrames = Math.ceil(sampleRate * leadMs / 1000);
    this.reservePaddingMs = reservePaddingMs;
    this.reserveFloorMs = reserveFloorMs;
    this.reserveFrames = 0;
    this.minimumReserveFrames = Infinity;
    this.recentMinimumMs = Infinity;
    this.deliveries = 0;
    this.paused = false;
    this.missingFrames = 0;
    this.lastUnderrun = -Infinity;
    this.recoverySince = -Infinity;
    this.volume = 1;
    this.port.onmessage = ({ data }) => {
      if (typeof data === 'number') {
        this.volume = data;
      } else if (data.type === 'trace') {
        if (data.record) {
          this.trace = { id: data.id, deliveries: [], gaps: [], missing: 0, discardedFrames: 0 };
        } else if (this.trace?.id === data.id) {
          this.recordTraceGap();
          const { id, deliveries, gaps, discardedFrames } = this.trace;
          this.port.postMessage({ type: 'trace', source: 'audio', id, deliveries, gaps, discardedFrames,
                                  frame: currentFrame });
          this.trace = undefined;
        }
      } else {
        data.onmessage = ({ data: block }) => {
          if (typeof block === 'boolean') {
            if (this.trace?.missing) this.recordTraceGap();
            this.paused = block;
            this.missingFrames = this.reserveFrames = this.deliveries = 0;
            this.minimumReserveFrames = Infinity;
            this.recentMinimumMs = Infinity;
            this.lastUnderrun = this.recoverySince = -Infinity;
            return;
          }
          if (!block.byteLength || block.byteLength % 4 !== 0) return;
          const samples = new Int16Array(block);
          if (this.trace && this.trace.deliveries.length < 4096) {
            this.trace.deliveries.push([currentFrame, this.available, samples.length / 2]);
          }
          if (this.available > this.maxReserveFrames) this.trimReserve();
          if (!this.leadingFrames) {
            this.observeUnderrun();
            // A high average can hide low reserves when the browser renders several blocks at once.
            this.reserveFrames += this.available;
            this.minimumReserveFrames = Math.min(this.minimumReserveFrames, this.available);
            if (++this.deliveries === 8) {
              const reserveMs = 1000 * this.reserveFrames / (sampleRate * this.deliveries);
              const minimumMs = 1000 * this.minimumReserveFrames / sampleRate;
              const boost = this.reservePaddingMs + this.reserveBoost();
              const target = Math.min(14 + boost, Math.max(10 + boost, reserveMs));
              const minimumTarget = this.reserveFloorMs + boost / 2;
              // Keep a low reading through subsequent bursts. Let the estimate recover by 1 ms per report.
              this.recentMinimumMs = Math.min(minimumMs, this.recentMinimumMs + 1);
              const error = Math.min(reserveMs - target, this.recentMinimumMs - minimumTarget);
              const correction = Math.max(-160, Math.min(160, Math.round(30 * error)));
              data.postMessage(correction);
              this.reserveFrames = this.deliveries = 0;
              this.minimumReserveFrames = Infinity;
            }
          }
          this.queue.push(samples);
          this.available += samples.length / 2;
        };
      }
    };
  }

  trimReserve() {
    // A burst can exceed the reserve by a fraction of a block. Skip only
    // the oldest excess samples so the next render can use the rest.
    let excess = this.available - this.maxReserveFrames;
    if (this.trace) this.trace.discardedFrames += excess;
    this.available = this.maxReserveFrames;
    while (excess > 0) {
      const samples = this.queue[0];
      const frames = Math.min(excess, (samples.length - this.offset) / 2);
      excess -= frames;
      this.offset += frames * 2;
      if (this.offset === samples.length) {
        this.queue.shift();
        this.offset = 0;
      }
    }
  }

  recordTraceGap() {
    const trace = this.trace;
    if (trace.missing && trace.gaps.length < 4096) trace.gaps.push([trace.firstMissing, trace.missing]);
    trace.missing = 0;
  }

  observeUnderrun() {
    if (this.trace?.missing) this.recordTraceGap();
    const missing = this.missingFrames;
    this.missingFrames = 0;
    if (missing >= sampleRate * 0.002 && missing < sampleRate * 0.1) {
      // Count each delivery gap once, even when it spans several render quanta.
      if (currentFrame - this.lastUnderrun < 4 * sampleRate || this.reserveBoost()) {
        this.recoverySince = currentFrame;
      }
      this.lastUnderrun = currentFrame;
    } else if (missing >= sampleRate * 0.1) {
      // Device interruptions this long cannot be covered with a low-latency queue.
      this.lastUnderrun = this.recoverySince = -Infinity;
    }
  }

  reserveBoost() {
    // Hold the extra reserve through short interruptions, then give it back gradually.
    const secondsSinceRecovery = (currentFrame - this.recoverySince) / sampleRate;
    return 12 * Math.max(0, Math.min(1, (9 - secondsSinceRecovery) / 4));
  }

  process(_inputs, outputs) {
    if (!this.available && this.leadingFrames) return true;
    const [left, right] = outputs[0];
    const gain = this.volume / 32768;
    const first = Math.min(left.length, this.leadingFrames);
    this.leadingFrames -= first;
    let frame = first;
    for (; frame < left.length && this.available; ++frame) {
      const block = this.queue[0];
      left[frame] = block[this.offset++] * gain;
      right[frame] = block[this.offset++] * gain;
      --this.available;
      if (this.offset === block.length) {
        this.queue.shift();
        this.offset = 0;
      }
    }
    if (!this.paused) {
      const missing = left.length - frame;
      if (missing && this.trace) {
        if (!this.trace.missing) this.trace.firstMissing = currentFrame + frame;
        this.trace.missing += missing;
      }
      this.missingFrames += missing;
    }
    return true;
  }
}
registerProcessor('amiga-pcm', AmigaPcmWorklet);

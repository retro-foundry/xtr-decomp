// Present the native renderer's cache-aligned BGRA framebuffer. This is the
// same pixel-footprint filter as SWOS, with no filtering at exact integer zoom.
export function openDisplay(canvas) {
  const gl = canvas.getContext('webgl2', { alpha: false, antialias: false, depth: false });
  if (!gl) return openCanvas2D(canvas);
  const program = gl.createProgram();
  function attach(type, source) {
    const shader = gl.createShader(type);
    gl.shaderSource(shader, source);
    gl.compileShader(shader);
    if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(shader));
    gl.attachShader(program, shader);
    gl.deleteShader(shader);
  }
  attach(gl.VERTEX_SHADER, `#version 300 es
    void main() {
      vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
      gl_Position = vec4(2.0 * corner - 1.0, 0.0, 1.0);
    }`);
  attach(gl.FRAGMENT_SHADER, `#version 300 es
    precision highp float;
    precision highp int;
    uniform sampler2D frame;
    uniform ivec2 sourceSize;
    uniform ivec2 outputSize;
    out vec4 colour;

    vec4 pixel(ivec2 at) { return vec4(texelFetch(frame, at, 0).bgr, 1.0); }

    void main() {
      ivec2 device = ivec2(gl_FragCoord.x, float(outputSize.y) - gl_FragCoord.y);
      ivec2 low = device * sourceSize;
      ivec2 high = low + sourceSize;
      ivec2 first = low / outputSize;
      ivec2 last = (high - 1) / outputSize;
      if (all(equal(first, last))) {
        colour = pixel(first);
        return;
      }
      vec4 total = vec4(0.0);
      for (int y = first.y; y <= last.y; ++y) {
        int dy = min(high.y, (y + 1) * outputSize.y) - max(low.y, y * outputSize.y);
        for (int x = first.x; x <= last.x; ++x) {
          int dx = min(high.x, (x + 1) * outputSize.x) - max(low.x, x * outputSize.x);
          total += pixel(ivec2(x, y)) * (float(dx) * float(dy));
        }
      }
      colour = total / (float(sourceSize.x) * float(sourceSize.y));
    }`);
  gl.linkProgram(program);
  if (!gl.getProgramParameter(program, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(program));
  gl.useProgram(program);
  gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
  const source = gl.getUniformLocation(program, 'sourceSize');
  const output = gl.getUniformLocation(program, 'outputSize');
  let width = 0, height = 0, pitch = 0, outWidth = 0, outHeight = 0;

  return (heap, offset, w, h, stride, ow, oh) => {
    if (pitch !== stride) {
      pitch = stride;
      gl.pixelStorei(gl.UNPACK_ROW_LENGTH, stride);
    }
    if (width !== w || height !== h) {
      width = w;
      height = h;
      gl.uniform2i(source, w, h);
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, w, h, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
    }
    if (outWidth !== ow || outHeight !== oh) {
      if (canvas.width !== ow) canvas.width = ow;
      if (canvas.height !== oh) canvas.height = oh;
      outWidth = ow;
      outHeight = oh;
      gl.viewport(0, 0, ow, oh);
      gl.uniform2i(output, ow, oh);
    }
    gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, w, h, gl.RGBA, gl.UNSIGNED_BYTE, heap, offset);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  };
}

function openCanvas2D(canvas) {
  const context = canvas.getContext('2d', { alpha: false });
  if (!context) throw new Error('Could not open the game display.');
  const source = document.createElement('canvas');
  const staging = source.getContext('2d');
  let frame;
  return (heap, offset, w, h, stride, ow, oh) => {
    if (!frame || frame.width !== w || frame.height !== h) {
      source.width = w;
      source.height = h;
      frame = staging.createImageData(w, h);
    }
    const rgba = frame.data;
    for (let y = 0, dst = 0; y < h; y++) {
      for (let src = offset + y * stride * 4, end = src + w * 4; src < end; src += 4, dst += 4) {
        rgba[dst] = heap[src + 2];
        rgba[dst + 1] = heap[src + 1];
        rgba[dst + 2] = heap[src];
        rgba[dst + 3] = 255;
      }
    }
    if (canvas.width !== ow) canvas.width = ow;
    if (canvas.height !== oh) canvas.height = oh;
    if (w === ow && h === oh) context.putImageData(frame, 0, 0);
    else {
      staging.putImageData(frame, 0, 0);
      context.imageSmoothingEnabled = !(ow % w === 0 && oh % h === 0);
      context.drawImage(source, 0, 0, ow, oh);
    }
  };
}

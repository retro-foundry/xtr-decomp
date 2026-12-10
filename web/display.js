// ZXSC (binaryfoundry/zxsc, Render.cpp, MIT) and F/A-18 use 12× nearest
// supersampling and trilinear mip filtering. See zxsc-LICENSE.txt.
const zxscFactor = 12;
const integralLevel = 2; // 12×, 6× and 3× levels are all exact nearest copies.

function menuLod(menu, w, h, ow, oh) {
  if (!menu || ow < w || oh < h || (ow % w === 0 && oh % h === 0)) return -1;
  return Math.max(0, Math.log2(zxscFactor * Math.max(w / ow, h / oh)));
}

// Present the native renderer's BGRA framebuffer. Keep SWOS's pixel-footprint
// filter for races, minification and exact integer copies.
export function openDisplay(canvas) {
  const gl = canvas.getContext('webgl2', { alpha: false, antialias: false, depth: false });
  if (!gl) return openCanvas2D(canvas);
  function compile(type, source) {
    const shader = gl.createShader(type);
    gl.shaderSource(shader, source);
    gl.compileShader(shader);
    if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(shader));
    return shader;
  }
  const vertex = compile(gl.VERTEX_SHADER, `#version 300 es
    void main() {
      vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
      gl_Position = vec4(2.0 * corner - 1.0, 0.0, 1.0);
    }`);
  const fragmentHeader = `#version 300 es
    precision highp float;
    precision highp int;
    uniform sampler2D frame;
    uniform ivec2 sourceSize;
    uniform ivec2 outputSize;
    out vec4 colour;

    vec4 pixel(ivec2 at) { return vec4(texelFetch(frame, at, 0).bgr, 1.0); }

    ivec2 devicePixel() {
      return ivec2(gl_FragCoord.x, float(outputSize.y) - gl_FragCoord.y);
    }`;

  function link(body) {
    const program = gl.createProgram();
    const fragment = compile(gl.FRAGMENT_SHADER, fragmentHeader + body);
    gl.attachShader(program, vertex);
    gl.attachShader(program, fragment);
    gl.deleteShader(fragment);
    gl.linkProgram(program);
    if (!gl.getProgramParameter(program, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(program));
    return {
      program,
      source: gl.getUniformLocation(program, 'sourceSize'),
      output: gl.getUniformLocation(program, 'outputSize'),
    };
  }

  const zxsc = link(`
    uniform int menuLevel;
    uniform float menuBlend;

    // Evaluate virtual mip texels directly instead of painting a 12×
    // texture every frame. Only upscales use this path, so a mip block
    // intersects at most two source pixels in either axis.
    const int supersample = ${zxscFactor};
    vec4 mipPixel(ivec2 at, int step) {
      ivec2 lo = at * step;
      ivec2 first = lo / supersample;
      if (step <= 4) return pixel(first);
      ivec2 hi = lo + step;
      ivec2 last = (hi - 1) / supersample;
      vec2 weight = vec2(max(hi - (first + 1) * supersample, ivec2(0))) / float(step);
      return mix(mix(pixel(first), pixel(ivec2(last.x, first.y)), weight.x),
                 mix(pixel(ivec2(first.x, last.y)), pixel(last), weight.x), weight.y);
    }

    vec4 menuSample(ivec2 device, int level) {
      int step = 1 << level;
      ivec2 size = sourceSize * supersample / step;
      vec2 p = clamp((vec2(device) + 0.5) * vec2(size) / vec2(outputSize) - 0.5,
                     vec2(0.0), vec2(size - 1));
      ivec2 a = ivec2(p);
      ivec2 b = min(a + 1, size - 1);
      vec2 t = fract(p);
      return mix(mix(mipPixel(a, step), mipPixel(ivec2(b.x, a.y), step), t.x),
                 mix(mipPixel(ivec2(a.x, b.y), step), mipPixel(b, step), t.x), t.y);
    }

    void main() {
      ivec2 device = devicePixel();
      colour = menuSample(device, menuLevel);
      if (menuBlend > 0.0) colour = mix(colour, menuSample(device, menuLevel + 1), menuBlend);
    }`);
  const area = link(`
    void main() {
      ivec2 device = devicePixel();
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
  gl.deleteShader(vertex);
  gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
  const menuLevel = gl.getUniformLocation(zxsc.program, 'menuLevel');
  const menuBlend = gl.getUniformLocation(zxsc.program, 'menuBlend');
  let width = 0, height = 0, pitch = 0, outWidth = 0, outHeight = 0;
  let previousMenu, current;

  return (heap, offset, w, h, stride, ow, oh, menu = false) => {
    if (menu !== previousMenu || w !== width || h !== height || ow !== outWidth || oh !== outHeight) {
      const lod = menuLod(menu, w, h, ow, oh);
      const next = lod < 0 ? area : zxsc;
      if (current !== next) {
        gl.useProgram(next.program);
        current = next;
      }
      gl.uniform2i(current.source, w, h);
      gl.uniform2i(current.output, ow, oh);
      if (next === zxsc) {
        const level = Math.floor(lod);
        gl.uniform1i(menuLevel, level);
        gl.uniform1f(menuBlend, Math.round((lod - level) * 255) / 255);
      }
      previousMenu = menu;
    }
    if (pitch !== stride) {
      pitch = stride;
      gl.pixelStorei(gl.UNPACK_ROW_LENGTH, stride);
    }
    if (width !== w || height !== h) {
      width = w;
      height = h;
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, w, h, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
    }
    if (outWidth !== ow || outHeight !== oh) {
      if (canvas.width !== ow) canvas.width = ow;
      if (canvas.height !== oh) canvas.height = oh;
      outWidth = ow;
      outHeight = oh;
      gl.viewport(0, 0, ow, oh);
    }
    gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, w, h, gl.RGBA, gl.UNSIGNED_BYTE, heap, offset);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  };
}

function openMenuMipchain(context, source) {
  // Canvas2D has no mip sampler. As in the SDL ports, use only the
  // necessary levels, starting from one integer nearest enlargement.
  const levels = [];
  const targets = [];
  return (w, h, ow, oh, lod) => {
    const low = Math.floor(lod);
    const blend = Math.round((lod - low) * 255) / 255;
    const first = Math.min(low, integralLevel);
    const high = low + (blend > 0 ? 1 : 0);
    for (let i = first; i <= high; i++) {
      const canvas = levels[i] ??= document.createElement('canvas');
      const target = targets[i] ??= canvas.getContext('2d', { alpha: false });
      const columns = Math.floor(w * zxscFactor / (1 << i));
      const rows = Math.floor(h * zxscFactor / (1 << i));
      if (canvas.width !== columns) canvas.width = columns;
      if (canvas.height !== rows) canvas.height = rows;
      target.imageSmoothingEnabled = i !== first;
      target.drawImage(i === first ? source : levels[i - 1], 0, 0, columns, rows);
    }
    context.imageSmoothingEnabled = true;
    context.drawImage(levels[low], 0, 0, ow, oh);
    if (blend > 0) {
      context.globalAlpha = blend;
      context.drawImage(levels[high], 0, 0, ow, oh);
      context.globalAlpha = 1;
    }
  };
}

function openCanvas2D(canvas) {
  const context = canvas.getContext('2d', { alpha: false });
  if (!context) throw new Error('Could not open the game display.');
  const source = document.createElement('canvas');
  const staging = source.getContext('2d');
  const drawMenuMipchain = openMenuMipchain(context, source);
  let frame;
  return (heap, offset, w, h, stride, ow, oh, menu = false) => {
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
      const lod = menuLod(menu, w, h, ow, oh);
      if (lod >= 0) drawMenuMipchain(w, h, ow, oh, lod);
      else {
        context.imageSmoothingEnabled = !(ow % w === 0 && oh % h === 0);
        context.drawImage(source, 0, 0, ow, oh);
      }
    }
  };
}

# Browser RNC1 decoder

Build the decoder with Emscripten and the Ancient v2.3.0 source checkout.
The output includes the ES module, WebAssembly codec, JavaScript wrapper,
and upstream license files. [Ancient v2.3.0](https://github.com/temisu/ancient/releases/tag/v2.3.0)

```console
emcmake cmake -S runtime/web/rnc1 -B projects/swos/build/web-rnc1 -G Ninja -DANCIENT_SOURCE_DIR=/path/to/ancient -DCMAKE_BUILD_TYPE=Release
cmake --build projects/swos/build/web-rnc1
```

Serve `unpack.mjs`, `rnc1-codec.mjs`, and `rnc1-codec.wasm` together.
Pass the bytes of a modern, 18-byte-header RNC1 file as a `Uint8Array`.
The decoder checks the packed and unpacked data and returns a new array.
Use the same unpacker for successive files.

```js
import { createRnc1Unpacker } from './unpack.mjs';

const unpack = await createRnc1Unpacker();
const rawBytes = unpack(packedBytes);
```

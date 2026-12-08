import createCodec from './rnc1-codec.mjs';

const headerSize = 18;
const maxSize = 16 * 1024 * 1024;

export async function createRnc1Unpacker(options) {
  const codec = await createCodec(options);
  return packed => {
    if (!(packed instanceof Uint8Array) || packed.byteLength <= headerSize ||
        packed.byteLength > maxSize + headerSize) {
      throw new Error('Invalid RNC1 input length.');
    }
    const header = new DataView(packed.buffer, packed.byteOffset, headerSize);
    const rawSize = header.getUint32(4);
    if (header.getUint32(0) !== 0x524e4301 || rawSize === 0 || rawSize > maxSize ||
        header.getUint32(8) !== packed.byteLength - headerSize) {
      throw new Error('Invalid RNC1 header or size.');
    }

    const input = codec._malloc(packed.byteLength);
    let output = 0;
    try {
      output = codec._malloc(rawSize);
      if (!input || !output) throw new Error('Unable to allocate the RNC1 buffers.');
      codec.HEAPU8.set(packed, input);
      if (!codec._amiga_unpack_rnc1(input, packed.byteLength, output, rawSize)) {
        throw new Error('RNC1 data did not decompress or pass its checksum.');
      }
      return codec.HEAPU8.slice(output, output + rawSize);
    } finally {
      codec._free(output);
      codec._free(input);
    }
  };
}

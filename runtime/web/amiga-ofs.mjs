const sectorSize = 512;
const sectorCount = 1760;
const dataHeaderSize = 24;
const dataCapacity = sectorSize - dataHeaderSize;
const directoryBuckets = 72;

export class AmigaOfsDisk {
  constructor(bytes) {
    if (!(bytes instanceof Uint8Array) || bytes.length !== sectorSize * sectorCount) {
      throw new Error('Expected an 880 KiB Amiga floppy image.');
    }
    const boot = new DataView(bytes.buffer, bytes.byteOffset, sectorSize);
    if (boot.getUint32(0) !== 0x444f5300) throw new Error('Expected an AmigaDOS OFS floppy (DOS0).');

    this.bytes = bytes;
    this.root = boot.getUint32(8) || sectorCount / 2;
    const root = this.readSector(this.root);
    if (root.getInt32(0) !== 2 || root.getInt32(508) !== 1 ||
        root.getUint32(12) !== directoryBuckets) {
      throw new Error('Invalid AmigaDOS root directory.');
    }
    this.volume = this.entryName(root);
  }

  readSector(sector) {
    if (sector < 2 || sector >= sectorCount) throw new Error(`OFS sector ${sector} is out of range.`);
    const block = new DataView(this.bytes.buffer, this.bytes.byteOffset + sector * sectorSize, sectorSize);
    let checksum = 0;
    for (let offset = 0; offset < sectorSize; offset += 4) {
      checksum = (checksum + block.getUint32(offset)) >>> 0;
    }
    if (checksum !== 0) throw new Error(`Invalid OFS checksum in sector ${sector}.`);
    return block;
  }

  entryName(block) {
    const length = block.getUint8(432);
    if (!length || length > 30) throw new Error('Invalid OFS directory entry name.');
    return String.fromCharCode(...new Uint8Array(block.buffer, block.byteOffset + 433, length));
  }

  find(directory, name) {
    const table = this.readSector(directory);
    const seen = new Set();
    const folded = name.toLowerCase();
    for (let bucket = 0; bucket < directoryBuckets; ++bucket) {
      let sector = table.getUint32(24 + 4 * bucket);
      while (sector) {
        if (seen.has(sector)) throw new Error(`OFS directory ${directory} reuses entry sector ${sector}.`);
        seen.add(sector);
        const entry = this.readSector(sector);
        if (entry.getInt32(0) !== 2 || entry.getUint32(4) !== sector ||
            entry.getUint32(500) !== directory) {
          throw new Error(`OFS directory ${directory} contains an invalid entry in sector ${sector}.`);
        }
        if (this.entryName(entry).toLowerCase() === folded) return { sector, entry };
        sector = entry.getUint32(496);
      }
    }
    throw new Error(`${name} is missing from ${this.volume}.`);
  }

  read(path) {
    const names = path.split('/');
    if (names.some(name => !name || name === '.' || name === '..')) {
      throw new Error(`Invalid OFS file path: ${path}`);
    }
    let directory = this.root;
    for (const name of names.slice(0, -1)) {
      const { sector, entry } = this.find(directory, name);
      if (entry.getInt32(508) !== 2) throw new Error(`${name} is not an OFS directory.`);
      directory = sector;
    }

    const { sector: header, entry } = this.find(directory, names.at(-1));
    const size = entry.getUint32(324);
    if (entry.getInt32(508) !== -3 || size > dataCapacity * (sectorCount - 2)) {
      throw new Error(`${path} has an invalid OFS file header.`);
    }
    const output = new Uint8Array(size);
    let sector = entry.getUint32(16);
    let position = 0;
    for (let sequence = 1; position < size; ++sequence) {
      const block = this.readSector(sector);
      const length = block.getUint32(12);
      if (block.getUint32(0) !== 8 || block.getUint32(4) !== header ||
          block.getUint32(8) !== sequence || !length ||
          length > dataCapacity || length > size - position) {
        throw new Error(`${path} has invalid OFS data in sector ${sector}.`);
      }
      output.set(new Uint8Array(block.buffer, block.byteOffset + dataHeaderSize, length), position);
      position += length;
      sector = block.getUint32(16);
    }
    if (sector) throw new Error(`${path} has OFS data after the recorded file length.`);
    return output;
  }
}

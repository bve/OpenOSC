// Converts the instrument's BMP screenshot to PNG for browsers and MCP clients.
import { crc32, deflateSync } from 'node:zlib';
import { badReply } from './device.mjs';

function channel(value, mask) {
  if (!mask) return 0;
  const shift = 31 - Math.clz32(mask & -mask); // Index of the lowest set bit.
  const bits = 32 - Math.clz32(mask >>> shift);
  const raw = (value & mask) >>> shift;
  return Math.round((raw * 255) / ((1 << bits) - 1));
}

export function bmpToRgb(bmp) {
  if (bmp.length < 54 || bmp.toString('latin1', 0, 2) !== 'BM') throw badReply('The screenshot is not a BMP image');
  const offset = bmp.readUInt32LE(10);
  const width = bmp.readInt32LE(18), rawHeight = bmp.readInt32LE(22);
  const bits = bmp.readUInt16LE(28), compression = bmp.readUInt32LE(30);
  const height = Math.abs(rawHeight);
  if (width <= 0 || width > 4096 || height === 0 || height > 4096) throw badReply('Unsupported BMP size');
  let masks;
  if (bits === 16) {
    if (compression === 3 && bmp.length >= 66 && offset >= 66) masks = [bmp.readUInt32LE(54), bmp.readUInt32LE(58), bmp.readUInt32LE(62)];
    else if (compression === 0) masks = [0x7c00, 0x03e0, 0x001f];
    else throw badReply('Unsupported BMP compression');
  } else if ((bits !== 24 && bits !== 32) || (compression !== 0 && compression !== 3)) throw badReply('Unsupported BMP format');
  const stride = Math.ceil((width * bits) / 32) * 4;
  if (offset + stride * height > bmp.length) throw badReply('Truncated BMP image');
  const rgb = Buffer.alloc(width * height * 3);
  for (let y = 0; y < height; ++y) {
    const row = offset + stride * (rawHeight > 0 ? height - 1 - y : y);
    for (let x = 0; x < width; ++x) {
      const out = (y * width + x) * 3;
      if (bits === 16) {
        const v = bmp.readUInt16LE(row + x * 2);
        rgb[out] = channel(v, masks[0]); rgb[out + 1] = channel(v, masks[1]); rgb[out + 2] = channel(v, masks[2]);
      } else {
        const p = row + x * (bits / 8);
        rgb[out] = bmp[p + 2]; rgb[out + 1] = bmp[p + 1]; rgb[out + 2] = bmp[p];
      }
    }
  }
  return { width, height, rgb };
}

function chunk(type, data) {
  const head = Buffer.alloc(8);
  head.writeUInt32BE(data.length, 0);
  head.write(type, 4, 'latin1');
  const crc = Buffer.alloc(4);
  crc.writeUInt32BE(crc32(Buffer.concat([head.subarray(4), data])), 0);
  return Buffer.concat([head, data, crc]);
}

export function rgbToPng({ width, height, rgb }) {
  const raw = Buffer.alloc((width * 3 + 1) * height);
  for (let y = 0; y < height; ++y) rgb.copy(raw, y * (width * 3 + 1) + 1, y * width * 3, (y + 1) * width * 3);
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(width, 0); ihdr.writeUInt32BE(height, 4);
  ihdr[8] = 8; ihdr[9] = 2; // 8-bit RGB.
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ihdr),
    chunk('IDAT', deflateSync(raw)), chunk('IEND', Buffer.alloc(0))]);
}

export function bmpToPng(bmp) { return rgbToPng(bmpToRgb(bmp)); }

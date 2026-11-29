// Side-by-side contact sheet for the Backdrop Dimming frames (audit/BACKDROP-LEGIBILITY.md), plus the mean luma of a region
// of each, so "legibility improves" is a number as well as a picture. Writes a PNG; reads the references the gate saved
// (out/native-reference/layers/game-data-utility-bright-{off,low,medium}.png) or any PNGs named on the command line.
//
//   bun work/legibility-sheet.ts --out C:/dev/out/legible/sheet.png [--crop x,y,w,h] [--scale 0.5] [--luma x,y,w,h] a.png b.png c.png
//
// The panels are laid out left to right with an 8 px gap. Nothing here is committed output: the frames are the app's own
// captures of a synthetic fixture, but the sheet stays under C:/dev/out like every other capture.
import { writeFileSync } from 'node:fs';
import { deflateSync } from 'node:zlib';
import { decodePng, parseCrop, type Crop } from './ab-compare.ts';

const args = process.argv.slice(2);
const files: string[] = [];
let out = '';
let crop: Crop | null = null;
let luma: Crop = [760, 430, 380, 40];   // just above the focused row title: inside the scrim, free of text
let scale = 0.5;
for (let i = 0; i < args.length; i++) {
  const a = args[i];
  if (a === '--out') out = args[++i];
  else if (a === '--crop') crop = parseCrop(args[++i]);
  else if (a === '--luma') luma = parseCrop(args[++i]);
  else if (a === '--scale') scale = Number(args[++i]);
  else files.push(a);
}
if (!out || files.length < 2 || !(scale > 0 && scale <= 1)) {
  console.error('usage: bun work/legibility-sheet.ts --out sheet.png [--crop x,y,w,h] [--scale s] [--luma x,y,w,h] a.png b.png [...]');
  process.exit(2);
}

const images = files.map(f => decodePng(f));
const [cx, cy, cw, ch] = crop ?? [0, 0, images[0].w, images[0].h];
const pw = Math.floor(cw * scale), ph = Math.floor(ch * scale), gap = 8;
const sheetW = pw * images.length + gap * (images.length - 1);
const sheet = new Uint8Array(sheetW * ph * 4).fill(255);

// Box-filter downscale of the crop into its panel.
images.forEach((img, n) => {
  const x0 = n * (pw + gap);
  for (let y = 0; y < ph; y++) for (let x = 0; x < pw; x++) {
    const sx0 = cx + Math.floor(x / scale), sx1 = Math.max(sx0 + 1, cx + Math.floor((x + 1) / scale));
    const sy0 = cy + Math.floor(y / scale), sy1 = Math.max(sy0 + 1, cy + Math.floor((y + 1) / scale));
    let r = 0, g = 0, b = 0, c = 0;
    for (let sy = sy0; sy < sy1; sy++) for (let sx = sx0; sx < sx1; sx++) {
      const o = (sy * img.w + sx) * 4;
      r += img.rgba[o]; g += img.rgba[o + 1]; b += img.rgba[o + 2]; c++;
    }
    const d = ((y) * sheetW + x0 + x) * 4;
    sheet[d] = r / c; sheet[d + 1] = g / c; sheet[d + 2] = b / c; sheet[d + 3] = 255;
  }
});

function crc32(buf: Buffer) {
  let c, crc = 0xffffffff;
  for (let n = 0; n < buf.length; n++) {
    c = (crc ^ buf[n]) & 0xff;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    crc = (crc >>> 8) ^ c;
  }
  return (crc ^ 0xffffffff) >>> 0;
}
function chunk(type: string, body: Buffer) {
  const head = Buffer.alloc(8);
  head.writeUInt32BE(body.length, 0);
  head.write(type, 4, 'latin1');
  const tail = Buffer.alloc(4);
  tail.writeUInt32BE(crc32(Buffer.concat([head.subarray(4), body])), 0);
  return Buffer.concat([head, body, tail]);
}
const stride = sheetW * 3 + 1;
const raw = Buffer.alloc(stride * ph);
for (let y = 0; y < ph; y++) for (let x = 0; x < sheetW; x++) {
  const s = (y * sheetW + x) * 4, d = y * stride + 1 + x * 3;
  raw[d] = sheet[s]; raw[d + 1] = sheet[s + 1]; raw[d + 2] = sheet[s + 2];
}
const ihdr = Buffer.alloc(13);
ihdr.writeUInt32BE(sheetW, 0); ihdr.writeUInt32BE(ph, 4); ihdr[8] = 8; ihdr[9] = 2;
writeFileSync(out, Buffer.concat([Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]),
  chunk('IHDR', ihdr), chunk('IDAT', deflateSync(raw)), chunk('IEND', Buffer.alloc(0))]));

// Mean Rec. 709 luma (0..255, display-encoded) of the region in every input; the ratio to the first is the dimming.
const [lx, ly, lw, lh] = luma;
const means = images.map(img => {
  let sum = 0;
  for (let y = ly; y < ly + lh; y++) for (let x = lx; x < lx + lw; x++) {
    const o = (y * img.w + x) * 4;
    sum += 0.2126 * img.rgba[o] + 0.7152 * img.rgba[o + 1] + 0.0722 * img.rgba[o + 2];
  }
  return sum / (lw * lh);
});
console.log(`sheet ${sheetW}x${ph} -> ${out}`);
files.forEach((f, i) => console.log(`  ${f}  mean luma [${luma.join(',')}] = ${means[i].toFixed(1)}  (${(means[i] / means[0] * 100).toFixed(1)}% of first)`));

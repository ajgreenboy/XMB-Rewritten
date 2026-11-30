// A background-insensitive text measure: the XMB's ribbon and particles sit behind its labels and move between any two
// captures (the console scores SSIM 0.745 against itself on the item label row), so a plain crop SSIM measures the
// cloth, not the text. Text is sharp and bright; the cloth is soft. So both frames are high-passed (luma minus a
// box blur of the same luma), which keeps the glyphs and their glow and drops the low-frequency backdrop, and then:
//   - textPsnr:  PSNR of the high-passed luma over the reference's text pixels, dilated to take in the glow;
//   - glyphIoU:  intersection over union of the two frames' glyph cores (high-pass above a threshold).
// Read-only; no image is written.
import type { Crop } from './ab-compare.ts';

export type TextScore = { textPsnr: number; glyphIoU: number; maskPixels: number };

type Img = { w: number; h: number; rgba: Uint8Array };

const BLUR = 9;          // box-blur radius (px): wider than a stroke, narrower than the cloth's features
const CORE = 40;         // high-pass luma above this is glyph core
const DILATE = 3;        // core dilated by this many px to include the glow

function lumaOf(img: Img, x0: number, y0: number, w: number, h: number) {
  const out = new Float32Array(w * h);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const i = ((y0 + y) * img.w + (x0 + x)) * 4;
    out[y * w + x] = 0.299 * img.rgba[i] + 0.587 * img.rgba[i + 1] + 0.114 * img.rgba[i + 2];
  }
  return out;
}
function highPass(l: Float32Array, w: number, h: number) {
  // separable box blur via prefix sums, clamped at the edges
  const tmp = new Float32Array(w * h), blur = new Float32Array(w * h);
  for (let y = 0; y < h; y++) {
    let acc = 0; const row = y * w; const pre = new Float32Array(w + 1);
    for (let x = 0; x < w; x++) { acc += l[row + x]; pre[x + 1] = acc; }
    for (let x = 0; x < w; x++) { const a = Math.max(0, x - BLUR), b = Math.min(w, x + BLUR + 1); tmp[row + x] = (pre[b] - pre[a]) / (b - a); }
  }
  for (let x = 0; x < w; x++) {
    const pre = new Float32Array(h + 1); let acc = 0;
    for (let y = 0; y < h; y++) { acc += tmp[y * w + x]; pre[y + 1] = acc; }
    for (let y = 0; y < h; y++) { const a = Math.max(0, y - BLUR), b = Math.min(h, y + BLUR + 1); blur[y * w + x] = (pre[b] - pre[a]) / (b - a); }
  }
  const hp = new Float32Array(w * h);
  for (let i = 0; i < hp.length; i++) hp[i] = l[i] - blur[i];
  return hp;
}
function dilate(mask: Uint8Array, w: number, h: number, r: number) {
  const out = new Uint8Array(w * h);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) if (mask[y * w + x])
    for (let dy = -r; dy <= r; dy++) for (let dx = -r; dx <= r; dx++) {
      const yy = y + dy, xx = x + dx; if (yy >= 0 && yy < h && xx >= 0 && xx < w) out[yy * w + xx] = 1;
    }
  return out;
}

// Particles are sharp too, but they are specks: glyph cores are joined into strokes of at least MIN_COMPONENT pixels.
const MIN_COMPONENT = 24;
function dropSpecks(mask: Uint8Array, w: number, h: number) {
  const seen = new Uint8Array(w * h), stack: number[] = [];
  for (let s = 0; s < w * h; s++) {
    if (!mask[s] || seen[s]) continue;
    const comp: number[] = []; stack.push(s); seen[s] = 1;
    while (stack.length) { const i = stack.pop()!; comp.push(i); const x = i % w, y = (i / w) | 0;
      for (const [dx, dy] of [[1, 0], [-1, 0], [0, 1], [0, -1], [1, 1], [-1, -1], [1, -1], [-1, 1]]) {
        const xx = x + dx, yy = y + dy; if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
        const j = yy * w + xx; if (mask[j] && !seen[j]) { seen[j] = 1; stack.push(j); } } }
    if (comp.length < MIN_COMPONENT) for (const i of comp) mask[i] = 0;
  }
  return mask;
}

export function textScore(reference: Img, candidate: Img, crop: Crop): TextScore {
  const [x0, y0, w, h] = crop;
  const hr = highPass(lumaOf(reference, x0, y0, w, h), w, h);
  const hc = highPass(lumaOf(candidate, x0, y0, w, h), w, h);
  const coreR = new Uint8Array(w * h), coreC = new Uint8Array(w * h);
  for (let i = 0; i < w * h; i++) { coreR[i] = hr[i] > CORE ? 1 : 0; coreC[i] = hc[i] > CORE ? 1 : 0; }
  dropSpecks(coreR, w, h); dropSpecks(coreC, w, h);
  const mask = dilate(coreR, w, h, DILATE);
  let se = 0, n = 0, inter = 0, union = 0;
  for (let i = 0; i < w * h; i++) {
    if (mask[i]) { const d = hr[i] - hc[i]; se += d * d; n++; }
    if (coreR[i] || coreC[i]) { union++; if (coreR[i] && coreC[i]) inter++; }
  }
  const mse = n ? se / n : 0;
  return { textPsnr: mse === 0 ? Infinity : 10 * Math.log10(255 * 255 / mse), glyphIoU: union ? inter / union : 1, maskPixels: n };
}

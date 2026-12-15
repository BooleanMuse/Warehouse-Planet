// SPDX-License-Identifier: MPL-2.0
// WAREHOUSE PLANET - MOD MAKER card reader: the frames read off the page's thread (wpc.js / wpc.wasm, built from
// companion/src/wpcode.c, modcard.c and web_cards.c).
importScripts("wpc.js");
let M = null;
const ready = WPC().then(m => { M = m; postMessage({ ready: true }); });

onmessage = async e => {
  await ready;
  const d = e.data;
  if (d.reset) { M._wc_reset(); return; }
  const { w, h, rgba } = d;
  const n = w * h, p = M._malloc(n), px = new Uint8ClampedArray(rgba);
  const g = M.HEAPU8.subarray(p, p + n);
  for (let i = 0, j = 0; i < n; i++, j += 4) g[i] = (px[j] * 77 + px[j + 1] * 150 + px[j + 2] * 29) >> 8;
  const t0 = performance.now(), r = M._wc_frame(p, w, h);
  M._free(p);
  const out = { r, ms: Math.round(performance.now() - t0), count: M._wc_count(), last: M._wc_last(), got: [] };
  for (let i = 0; i < out.count; i++) out.got.push(M._wc_got(i));
  if (r === 2) {
    out.kind = M._wc_kind();
    out.name = M.UTF8ToString(M._wc_name());
    const fp = M._wc_file(), fn = M._wc_file_n();
    out.file = M.HEAPU8.slice(fp, fp + fn);
  }
  postMessage(out);
};

// SPDX-License-Identifier: MPL-2.0
// WAREHOUSE PLANET - the emulator on a phone held upright: the FM-1's panel rearranged to fit the narrow screen, the
// way a phone synth lays out. Top: MASTER, SELECT, PRESETS, ALGORITHM and OCT beside the screen; then KNOB 1-4 and
// the twelve buttons; then the keyboard in two rows (the upper notes above, the lower below). Every part keeps its
// size, so the controls stay as big as the drawing allows. Sideways, or on a wide screen, the panel is as it was.
// (publish_site.sh adds this to emu/index.html after fm1-base's panel script: it moves what that script drew.)
(() => {
  "use strict";
  const svg = document.getElementById("panel"), dev = document.getElementById("device"), cv = document.getElementById("screen");
  if (!svg || !dev || !cv) return;
  const W0 = 1000, H0 = 640, W = 530, H = 1140;
  // the regions, in the drawing's own units: where each part's centre is, and where it goes
  const R = {
    left: { dx: -40, dy: -20 }, screen: { dx: -30, dy: -20 }, right: { dx: -503, dy: 248 },
    up: { dx: -440, dy: 230, tray: [6, 570, 518, 270] }, low: { dx: 24, dy: 520, tray: [60, 860, 410, 270] },
  };
  const region = (cx, cy) => cy < 330 ? (cx < 290 ? "left" : cx < 550 ? "screen" : "right") : (cx < 446 ? "low" : "up");
  const body = svg.firstElementChild, kids = [...svg.children].slice(1);
  const bodyAt = ["x", "y", "width", "height"].map((a) => body.getAttribute(a));
  const groups = {};
  for (const name of Object.keys(R)) {
    const g = document.createElementNS("http://www.w3.org/2000/svg", "g");
    if (R[name].tray) {             // the keyboard's two trays (in place of the one long tray)
      const t = document.createElementNS("http://www.w3.org/2000/svg", "rect");
      const [x, y, w, h] = R[name].tray;
      Object.entries({ x: x - R[name].dx, y: y - R[name].dy, width: w, height: h, rx: 14, fill: "#26282c" }).forEach(([k, v]) => t.setAttribute(k, v));
      t.style.display = "none"; g.appendChild(t); R[name].trayEl = t;
    }
    svg.appendChild(g); groups[name] = g;
  }
  let longTray = null;
  for (const c of kids) {
    const b = c.getBBox();
    if (b.width > 900) { longTray = c; svg.insertBefore(c, groups.left); continue; }   // under every part
    groups[region(b.x + b.width / 2, b.y + b.height / 2)].appendChild(c);
  }
  // the controls over the drawing: their places, as the panel's script set them (percent of 1000 x 640)
  const hits = [...document.querySelectorAll("#controls .hit")].map((d) => ({
    d, x: parseFloat(d.style.left) * W0 / 100, y: parseFloat(d.style.top) * H0 / 100,
    w: parseFloat(d.style.width) * W0 / 100, h: parseFloat(d.style.height) * H0 / 100,
  }));
  const cv0 = { x: 318, y: 62, w: 200, h: 200 };
  const pct = (v, of) => `${v * 100 / of}%`;
  const turn = document.querySelector(".turn");
  const q = matchMedia("(orientation: portrait) and (max-width: 700px)");
  function lay() {
    const phone = q.matches, Wn = phone ? W : W0, Hn = phone ? H : H0;
    svg.setAttribute("viewBox", `0 0 ${Wn} ${Hn}`);
    if (phone) { body.setAttribute("width", W - 8); body.setAttribute("height", H - 8); }
    else ["x", "y", "width", "height"].forEach((a, i) => body.setAttribute(a, bodyAt[i]));
    for (const [name, r] of Object.entries(R)) {
      groups[name].setAttribute("transform", phone ? `translate(${r.dx} ${r.dy})` : "");
      if (r.trayEl) r.trayEl.style.display = phone ? "" : "none";
    }
    if (longTray) longTray.style.display = phone ? "none" : "";
    for (const h of hits) {
      const r = phone ? R[region(h.x + h.w / 2, h.y + h.h / 2)] : { dx: 0, dy: 0 };
      Object.assign(h.d.style, { left: pct(h.x + r.dx, Wn), top: pct(h.y + r.dy, Hn), width: pct(h.w, Wn), height: pct(h.h, Hn) });
    }
    const s = phone ? R.screen : { dx: 0, dy: 0 };
    Object.assign(cv.style, { left: pct(cv0.x + s.dx, Wn), top: pct(cv0.y + s.dy, Hn), width: pct(cv0.w, Wn), height: pct(cv0.h, Hn) });
    dev.style.aspectRatio = `${Wn} / ${Hn}`;
    dev.style.minWidth = phone ? "0" : "";
    dev.style.maxWidth = phone ? "min(100%, 62vh)" : "";
    dev.style.margin = phone ? "0 auto" : "";
    if (turn) turn.style.display = "none";
  }
  q.addEventListener("change", lay);
  lay();
})();

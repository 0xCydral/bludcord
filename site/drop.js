/* The living drop on the window's upper edge. Its body is the teardrop curve x = sin t · sin(t/2), y = -cos t, which keeps its volume
   and swings as drops do, in waves that run around it (Rayleigh 1879); after apps/bludcord/blood/drop.blood. */
"use strict";
const Drop = (() => {
  const N = 72, SPAN = 1.3, BELLY = .334, SEAT = .77, TAU = Math.PI * 2;
  let canvas, g, r = 50, fx = 0, fy = 0, side = 0, dpr = 1;
  let y = 0, vy = 0, long = 0, longV = 0, bend = 0, bendV = 0, turn = 0, turnV = 0, full = 1, wide = 1;
  const wave = new Float32Array(8), waveV = new Float32Array(8);
  let time = 0, blink = 2, glad = 0, gape = 0, look = [0, 0], eye = [0, 0], up = null;
  const px = new Float32Array(N), py = new Float32Array(N), ring = [];
  for (let i = 0; i < N; i++) {
    const t = i / N * TAU, h = Math.sin(t / 2), gx = Math.cos(t) * h + .5 * Math.sin(t) * Math.cos(t / 2), gy = Math.sin(t), l = Math.max(Math.hypot(gx, gy), 1e-4);
    ring.push({ x: SPAN * Math.sin(t) * h, y: -SPAN * (Math.cos(t) + BELLY), ox: gy / l, oy: -gx / l, w: [3, 4, 5, 6].flatMap(n => [Math.cos(n * t) * h, Math.sin(n * t) * h]) });
  }
  const clamp = (v, a, b) => Math.min(b, Math.max(a, v));
  function init(el) { canvas = el; g = el.getContext("2d"); }
  function layout(x, floor, radius) {
    fx = x; fy = floor; r = radius; side = Math.ceil(r * 5.6); dpr = Math.min(window.devicePixelRatio || 1, 2);
    canvas.width = canvas.height = Math.round(side * dpr); canvas.style.width = canvas.style.height = side + "px";
    canvas.style.transform = `translate(${x - side / 2}px,${floor - side * .82}px)`;
  }
  const body = () => r * full;
  const middle = () => fy + y - body() * SEAT * Math.exp(long);
  function knock(t, much) { for (let k = 0; k < 4; k++) { const n = k + 3, w = Math.exp(-n * n * .045); waveV[k * 2] += much * w * Math.cos(n * t); waveV[k * 2 + 1] += much * w * Math.sin(n * t); } }
  function step(dt) {
    const quick = 46 / r, off = long - .012 * Math.sin(time * 1.9);
    longV += (-off * (1 + 2 * off * off) * 430 * quick - longV * 7.5) * dt; long = clamp(long + longV * dt, -.6, .42);
    turnV += ((eye[0] * .07 - turn) * 240 - turnV * 17) * dt; turn += turnV * dt;
    bendV += (-(bend + eye[0] * .05) * 330 * quick - bendV * 11) * dt; bend = clamp(bend + bendV * dt, -.6, .6);
    for (let k = 0; k < 4; k++) { const n = k + 3, pitch = n * (n * n - 1) * 62 * quick, fade = n * (n - 1) * 1.5;
      for (const i of [k * 2, k * 2 + 1]) { waveV[i] += (-wave[i] * pitch - waveV[i] * fade) * dt; wave[i] = clamp(wave[i] + waveV[i] * dt, -.11, .11); } }
    if (y < 0 || vy < 0) { vy += 1900 * dt; y += vy * dt; if (y >= 0) { longV -= vy * .011; knock(Math.PI, vy * .0022); y = 0; vy = vy > 260 ? -vy * .22 : 0; } }
  }
  function advance(dt) {
    time += dt;
    const mx = (look[0] - fx), my = look[1] - middle(), l = Math.hypot(mx, my) || 1, far = Math.min(1, l / 260);
    const want = up ? [clamp((up.x - fx) / 60, -.5, .5), -1] : [mx / l * far, my / l * far];
    for (const i of [0, 1]) eye[i] += (want[i] - eye[i]) * Math.min(1, dt * 9);
    glad = Math.max(0, glad - dt); gape += ((up ? 1 : 0) - gape) * Math.min(1, dt * 14); full += (1 - full) * Math.min(1, dt * .12);
    blink -= dt; if (blink < -.13) blink = 1.6 + Math.random() * 4;
    const n = Math.ceil(dt / .004); for (let i = 0; i < n; i++) step(dt / n);
  }
  function outline() {
    const R = body(), hi = Math.exp(long), w = 1 / hi, c = Math.cos(turn), s = Math.sin(turn), base = SPAN * (1 - BELLY), cy = middle(), low = fy + y, soft = R * .1;
    let area = 0;
    for (let i = 0; i < N; i++) {
      const o = ring[i]; let out = 0; for (let k = 0; k < 8; k++) out += wave[k] * o.w[k];
      let X = (o.x + o.ox * out) * w; const Y = (o.y + o.oy * out) * hi, a = (base * hi - Y) / (SPAN * 2 * hi); X += bend * a * a;
      px[i] = (X * c - Y * s) * R; py[i] = cy + (X * s + Y * c) * R;
      const over = py[i] - (low - soft); if (over > 0) py[i] = low - soft * Math.exp(-over / soft);
    }
    for (let i = 0; i < N; i++) { const j = (i + 1) % N; area += px[i] * py[j] - px[j] * py[i]; }
    wide = clamp(2.1333 * SPAN * SPAN * R * R / Math.max(Math.abs(area / 2), 1), .8, 1.4);
    for (let i = 0; i < N; i++) px[i] = fx + px[i] * wide;
  }
  const blob = (x, y, w, h, stops) => { g.save(); g.translate(x, y); g.scale(w, h); const f = g.createRadialGradient(0, 0, 0, 0, 0, 1); for (const [a, c] of stops) f.addColorStop(a, c); g.fillStyle = f; g.fillRect(-1, -1, 2, 2); g.restore(); };
  function draw() {
    const R = body(), hi = Math.exp(long), cy = middle(), ox = fx - side / 2, oy = fy - side * .82;
    outline();
    g.setTransform(dpr, 0, 0, dpr, 0, 0); g.clearRect(0, 0, side, side); g.translate(-ox, -oy);
    // Its light on the ground.
    const near = 1 / (1 - y / R * .8);
    g.save(); g.beginPath(); g.rect(ox, fy + 1, side, side); g.clip();
    blob(fx, fy, R * 2.1, R * .82, [[0, `rgba(255,36,66,${.62 * near})`], [.45, `rgba(224,20,50,${.26 * near})`], [1, "rgba(224,20,50,0)"]]); g.restore();
    const tip = R * .035;
    g.beginPath();
    for (let i = 0; i < N; i++) { const j = (i + 1) % N, mx = (px[i] + px[j]) / 2, my = (py[i] + py[j]) / 2; if (i) g.quadraticCurveTo(px[i], py[i] + (i < 2 || i > N - 2 ? tip : 0), mx, my); else g.moveTo(mx, my); }
    g.quadraticCurveTo(px[0], py[0] + tip, (px[0] + px[1]) / 2, (py[0] + py[1]) / 2); g.closePath();
    g.save(); g.clip();
    g.fillStyle = "#d80a2e"; g.fillRect(ox, oy, side, side);
    // What is on it goes along with its shape.
    g.translate(fx, cy); g.transform(wide / hi, 0, -bend * .5 - turn * .8, hi, 0, 0);
    blob(-.16 * R, .12 * R, 1.35 * R, 1.35 * R, [[0, "#ff2643"], [.45, "rgba(240,14,48,.85)"], [1, "rgba(216,10,46,0)"]]);
    blob(.98 * R, -.02 * R, .95 * R, 1.7 * R, [[0, "rgba(92,0,24,.85)"], [.55, "rgba(120,0,28,.42)"], [1, "rgba(120,0,28,0)"]]);
    blob(-1.12 * R, -.5 * R, .55 * R, 1.3 * R, [[0, "rgba(110,0,26,.6)"], [1, "rgba(110,0,26,0)"]]);
    blob(0, .86 * R, .95 * R, .42 * R, [[0, "rgba(255,96,116,.62)"], [1, "rgba(255,60,86,0)"]]);
    // The window it is by, and the sky behind it.
    g.save(); g.translate(-.40 * R, -.62 * R); g.rotate(.53);
    const s = g.createLinearGradient(0, -.44 * R, 0, .44 * R); s.addColorStop(0, "rgba(255,255,255,.96)"); s.addColorStop(.7, "rgba(255,238,240,.78)"); s.addColorStop(1, "rgba(255,190,200,.12)");
    g.fillStyle = s; g.beginPath(); g.moveTo(.05 * R, -.46 * R); g.quadraticCurveTo(-.17 * R, -.1 * R, -.12 * R, .30 * R); g.quadraticCurveTo(-.06 * R, .46 * R, .05 * R, .34 * R); g.quadraticCurveTo(.10 * R, -.05 * R, .05 * R, -.46 * R); g.fill(); g.restore();
    g.save(); g.translate(.56 * R, -.12 * R); g.rotate(-.42); blob(0, 0, .13 * R, .36 * R, [[0, "rgba(255,190,200,.62)"], [.5, "rgba(255,150,165,.28)"], [1, "rgba(255,140,155,0)"]]); g.restore();
    face(R);
    g.restore();
  }
  function face(R) {
    const X = eye[0] * .27 * R, Y = .15 * R + eye[1] * .16 * R, ink = "#17050a", shut = blink < 0 || (glad > 0 && gape < .3), narrow = 1 - Math.abs(eye[0]) * .1;
    for (const s of [-1, 1]) {
      const x = X + s * .345 * R * narrow, w = s * eye[0] > 0 ? .9 : 1;
      blob(x + s * .24 * R, Y + .23 * R, .2 * R, .13 * R, [[0, "rgba(255,150,165,.78)"], [1, "rgba(255,150,165,0)"]]);
      g.strokeStyle = g.fillStyle = ink; g.lineWidth = .064 * R; g.lineCap = "round";
      if (shut) { g.beginPath(); glad > 0 ? g.arc(x, Y + .05 * R, .1 * R, Math.PI * 1.1, Math.PI * 1.9) : (g.moveTo(x - .09 * R, Y + .02 * R), g.lineTo(x + .09 * R, Y + .02 * R)); g.stroke(); continue; }
      g.beginPath(); g.ellipse(x, Y, .108 * R * w, .155 * R, 0, 0, TAU); g.fill();
      g.fillStyle = "#fff"; g.beginPath(); g.arc(x - .035 * R, Y - .062 * R, .04 * R, 0, TAU); g.fill();
      g.globalAlpha = .55; g.beginPath(); g.arc(x + .04 * R, Y + .06 * R, .019 * R, 0, TAU); g.fill(); g.globalAlpha = 1;
    }
    const my = Y + .2 * R; g.fillStyle = g.strokeStyle = ink; g.lineWidth = .052 * R;
    if (gape > .15) { g.beginPath(); g.ellipse(X, my + .06 * R, .08 * R * gape, .11 * R * gape, 0, 0, TAU); g.fill(); }
    else { g.beginPath(); g.moveTo(X - .1 * R, my); g.quadraticCurveTo(X, my + (glad > 0 ? .19 : .13) * R, X + .1 * R, my); g.stroke(); }
  }
  /* Where its upper side is, above that place. */
  const top = x => { const d = Math.abs(x - fx) / body(); return d > .8 ? 1e9 : middle() - body() * (1.62 - 1.5 * d); };
  function take(x, size, v) { longV -= 1.6 + v * .0016; knock(0, .5); bendV += (x - fx) / r * 5; full = Math.min(1.14, full + size / r * .10); glad = .9; }
  const hit = (x, z) => { const dy = (z - middle()) / body(), dx = (x - fx) / body(); return dy < .85 && dy > -1.5 && Math.abs(dx) < (dy < -.2 ? .75 + dy * .4 : 1.02); };
  function poke(x) { glad = 1.1; bendV += (fx - x) / r * 9; knock(Math.PI * (x > fx ? .6 : 1.4), 1.6); longV -= 3; vy = -430 - Math.random() * 110; y = Math.min(y, -.01); }
  return { init, layout, advance, draw, take, top, hit, poke, watch: (x, z) => { look = [x, z]; }, await: f => { up = f; }, get foot() { return fy; }, get x() { return fx; }, get r() { return r; } };
})();

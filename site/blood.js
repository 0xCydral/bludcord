/* Blood seeps along the window's upper edge, gathers into drops that hang, stretch and let go, lands on the letters, runs down them
   and soaks in until the word is red. After apps/bludcord/blood/title.blood, which does the same over the app's door.

   What moves is kept here, in CSS pixels; what is wet is kept in a picture on the graphics card: how much liquid lies on each place
   of the word, and how far it has soaked in. Everything liquid is drawn as soft shapes that add up, cut off at one height, so that
   what touches runs together, and lit from the slope of the sum. */
"use strict";
const Blood = (() => {
  const HEAVY = 1500, MOST = 220, CUT = .5625;
  const QUAD = `#version 300 es
  in vec2 q; out vec2 uv; void main(){ uv=q; gl_Position=vec4(q*2.-1.,0,1); }`;
  const NOISE = `
  float h2(vec2 p){ p=fract(p*vec2(123.34,456.21)); p+=dot(p,p+45.32); return fract(p.x*p.y); }
  float vn(vec2 p){ vec2 i=floor(p),f=fract(p); f=f*f*(3.-2.*f);
    return mix(mix(h2(i),h2(i+vec2(1,0)),f.x),mix(h2(i+vec2(0,1)),h2(i+vec2(1,1)),f.x),f.y); }
  float fbm(vec2 p){ return vn(p)*.55+vn(p*2.13+7.)*.3+vn(p*4.7+19.)*.15; }`;
  /* A round thread from one end to the other, each with a thickness of its own. */
  const THREAD_V = `#version 300 es
  in vec2 q; in vec3 a, b; uniform vec4 box; uniform float reach; out vec2 p; flat out vec3 A, B;
  void main(){ vec2 lo=min(a.xy-a.z*reach,b.xy-b.z*reach), hi=max(a.xy+a.z*reach,b.xy+b.z*reach);
    p=mix(lo,hi,q); A=a; B=b; vec2 c=(p-box.xy)/box.zw*2.-1.; gl_Position=vec4(c.x,-c.y,0,1); }`;
  const THREAD_F = `#version 300 es
  precision highp float; in vec2 p; flat in vec3 A, B; uniform float reach; out vec4 o;
  void main(){ vec2 d=B.xy-A.xy; float t=clamp(dot(p-A.xy,d)/max(dot(d,d),1e-4),0.,1.);
    float k=length(p-A.xy-d*t)/(mix(A.z,B.z,t)*reach); if(k>=1.) discard; k=1.-k*k; o=vec4(k*k,0,0,0); }`;
  /* One turn of the wet picture: x is the liquid on the letters, y how far it soaked in. The soaking is a front that eats its way
     along (Fisher 1937), quicker downwards and where the paper is thirsty. y goes down in it. */
  const SOAK_F = `#version 300 es
  precision highp float; in vec2 uv; out vec4 o; uniform sampler2D wet, mask; uniform vec2 size; uniform float dt; uniform vec4 rub; uniform float rubs;
  ${NOISE}
  float at(vec2 c, float mid){ return mix(mid, texture(wet,c).y, step(.5,texture(mask,c).x)); }
  void main(){ vec2 e=1./size; float m=texture(mask,uv).x; vec2 w=texture(wet,uv).xy; vec2 px=uv*size;
    float n=fbm(px*.035); float s=w.y;
    float u=at(uv-vec2(0,e.y),s), sum=u+at(uv+vec2(0,e.y),s)+at(uv-vec2(e.x,0),s)+at(uv+vec2(e.x,0),s)-4.*s;
    s+=dt*((.4+1.*n)*sum+(1.+1.7*n)*max(u-s,0.)+(.14+.9*n)*s*(1.-s));
    s=max(s,smoothstep(.45,.8,w.x)*.92);
    float f=max(w.x-dt*(.035+.03*n),0.);
    if(rubs>0.){ vec2 a=rub.xy,d=rub.zw-a; float t=clamp(dot(px-a,d)/max(dot(d,d),1e-4),0.,1.);
      float k=1.-smoothstep(rubs*.55,rubs,length(px-a-d*t)+(vn(vec2(px.x*.05,px.y*.28))-.5)*rubs*.5); f*=1.-k; s*=1.-k*.96; }
    o=vec4(f,clamp(s,0.,1.)*step(.02,m),0,1); }`;
  const LOOK_F = `#version 300 es
  precision highp float; in vec2 uv; out vec4 o; uniform sampler2D liquid, wet, mask; uniform vec2 view; uniform vec4 word; uniform float time, edge, u, near, dpr;
  ${NOISE}
  vec2 place(vec2 p){ return (p-word.xy)/word.zw; }
  float inside(vec2 t){ return step(0.,t.x)*step(t.x,1.)*step(0.,t.y)*step(t.y,1.); }
  float lip(float x){ float a=abs(x-near)/(46.*u*.4+30.);
    return edge*(.35+1.5*vn(vec2(x*.010,time*.05))+.6*vn(vec2(x*.045+9.,time*.08))+1.5*exp(-a*a)); }
  float sum(vec2 p){ float f=texture(liquid,vec2(p.x/view.x,1.-p.y/view.y)).x;
    float k=max(p.y,0.)/(lip(p.x)*2.); if(k<1.){ k=1.-k*k; f+=k*k*(1.-min(f,1.)); }
    vec2 t=place(p); if(inside(t)>0.) f+=texture(wet,t).x*.98*texture(mask,t).x*(1.-smoothstep(0.,1.,f)); return f; }
  void main(){ vec2 p=vec2(uv.x,1.-uv.y)*view; vec2 t=place(p); float in_=inside(t), m=in_*texture(mask,t).x;
    vec4 c=vec4(0);
    if(m>0.){ float g=fbm(p*.09), s=texture(wet,t).y+(g-.5)*.22*step(.03,texture(wet,t).y);
      vec3 bone=vec3(.937,.922,.910)*(1.-.035*g), red=vec3(.845,.105,.215)*(.93+.12*g);
      float in2=smoothstep(.3,.62,s), rim=smoothstep(.12,.4,s)*(1.-smoothstep(.5,.95,s));
      vec3 ink=mix(bone,red,in2); ink*=1.-.3*rim;
      float sh=smoothstep(CUT-.42,CUT+.1,sum(p-vec2(1.4,2.6)*max(u*.45,.8))); ink*=1.-.42*sh;
      c=vec4(ink*m,m); }
    float f=sum(p);
    if(f>.2){ float h=.9; vec2 g=vec2(sum(p+vec2(h,0))-sum(p-vec2(h,0)),sum(p+vec2(0,h))-sum(p-vec2(0,h)))/(2.*h);
      float a=smoothstep(-.75,.75,(f-CUT)/max(length(g)/dpr,1e-3));
      if(a>0.){ vec3 n=normalize(vec3(-g*(5.+3.2*u),1.));
        float up=n.z*n.z; vec3 col=mix(vec3(.30,0.,.055),vec3(.80,.045,.14),up);
        col+=vec3(.34,.05,.08)*pow(max(dot(n,normalize(vec3(.35,.75,.55))),0.),3.)*(1.-up);
        vec3 l=normalize(vec3(-.45,-.72,.9)); float s=max(dot(n,l),0.); col*=.72+.42*s;
        col+=vec3(1.,.86,.88)*(smoothstep(.945,.985,s)*(1.-smoothstep(.93,1.,n.z))*.85+pow(s,18.)*.10);
        c=mix(c,vec4(col,1.),a); } }
    o=c; }`.replaceAll("CUT", CUT.toFixed(4));

  let gl, canvas, path, prog = {}, quad, threads, buf, ok = false;
  let W = 0, H = 0, dpr = 1, word = null, u = 1, maskTex, maskOf = null, wets = [], field = null, size = [0, 0];
  let hangs = [], flies = [], runs = [], spills = [], damp = [], time = 0, floor = null, drink = null;
  const mouse = { x: -1e4, y: -1e4, rub: null };
  const luck = (a, b) => a + Math.random() * (b - a);

  function program(v, f) {
    const p = gl.createProgram();
    for (const [kind, text] of [[gl.VERTEX_SHADER, v], [gl.FRAGMENT_SHADER, f]]) {
      const s = gl.createShader(kind); gl.shaderSource(s, text); gl.compileShader(s);
      if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s));
      gl.attachShader(p, s);
    }
    gl.bindAttribLocation(p, 0, "q"); gl.bindAttribLocation(p, 1, "a"); gl.bindAttribLocation(p, 2, "b");
    gl.linkProgram(p);
    if (!gl.getProgramParameter(p, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(p));
    const at = {}, n = gl.getProgramParameter(p, gl.ACTIVE_UNIFORMS);
    for (let i = 0; i < n; i++) { const name = gl.getActiveUniform(p, i).name; at[name] = gl.getUniformLocation(p, name); }
    return { p, at };
  }
  function target(w, h, format, kind) {
    const tex = gl.createTexture(), fbo = gl.createFramebuffer();
    gl.bindTexture(gl.TEXTURE_2D, tex);
    gl.texStorage2D(gl.TEXTURE_2D, 1, format, w, h);
    for (const k of [gl.TEXTURE_MIN_FILTER, gl.TEXTURE_MAG_FILTER]) gl.texParameteri(gl.TEXTURE_2D, k, kind);
    for (const k of [gl.TEXTURE_WRAP_S, gl.TEXTURE_WRAP_T]) gl.texParameteri(gl.TEXTURE_2D, k, gl.CLAMP_TO_EDGE);
    gl.bindFramebuffer(gl.FRAMEBUFFER, fbo);
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, tex, 0);
    if (gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE) throw new Error("no such target");
    gl.clearColor(0, 0, 0, 0); gl.clear(gl.COLOR_BUFFER_BIT);
    return { tex, fbo, w, h };
  }
  const drop = t => { if (t) { gl.deleteTexture(t.tex); gl.deleteFramebuffer(t.fbo); } };

  function init(el, outline) {
    canvas = el; path = outline;
    try {
      gl = el.getContext("webgl2", { alpha: true, premultipliedAlpha: true, antialias: false, powerPreference: "low-power" });
      if (!gl || !(gl.getExtension("EXT_color_buffer_float") || gl.getExtension("EXT_color_buffer_half_float"))) return false;
      prog = { thread: program(THREAD_V, THREAD_F), soak: program(QUAD, SOAK_F), look: program(QUAD, LOOK_F) };
      const q = gl.createBuffer(); gl.bindBuffer(gl.ARRAY_BUFFER, q);
      gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([0, 0, 1, 0, 0, 1, 1, 1]), gl.STATIC_DRAW);
      quad = gl.createVertexArray(); gl.bindVertexArray(quad); gl.enableVertexAttribArray(0); gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
      threads = gl.createVertexArray(); gl.bindVertexArray(threads); gl.enableVertexAttribArray(0); gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
      buf = gl.createBuffer(); gl.bindBuffer(gl.ARRAY_BUFFER, buf); gl.bufferData(gl.ARRAY_BUFFER, MOST * 24, gl.DYNAMIC_DRAW);
      for (const i of [1, 2]) { gl.enableVertexAttribArray(i); gl.vertexAttribPointer(i, 3, gl.FLOAT, false, 24, (i - 1) * 12); gl.vertexAttribDivisor(i, 1); }
      ok = true;
    } catch (e) { console.warn("no blood here:", e.message); ok = false; }
    return ok;
  }

  /* The word may be somewhere else, or larger: what is on it stays on it. */
  function layout(w, h, rect, ground) {
    const old = word, was = { W, wets, size };
    W = w; H = h; floor = ground;
    dpr = Math.min(window.devicePixelRatio || 1, 2, Math.sqrt(5e6 / (w * h)));
    canvas.width = Math.round(w * dpr); canvas.height = Math.round(h * dpr);
    word = rect; u = rect.h / 100;
    const k = Math.min(1.25, 2048 / rect.w), full = Math.min(dpr, 4096 / rect.w);
    size = [Math.round(rect.w * k), Math.round(rect.h * k)];
    const pic = (kw) => { const c = document.createElement("canvas"); c.width = Math.round(rect.w * kw); c.height = Math.round(rect.h * kw);
      const g = c.getContext("2d", { willReadFrequently: kw === 1 }); g.setTransform(c.width / 3472, 0, 0, c.height / 690, -64 * c.width / 3472, 0); g.fill(new Path2D(path)); return [c, g]; };
    const [big] = pic(full), [low, lg] = pic(1);
    maskOf = { w: low.width, h: low.height, a: lg.getImageData(0, 0, low.width, low.height).data };
    if (maskTex) gl.deleteTexture(maskTex);
    maskTex = gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D, maskTex);
    // Only how much of a place is letter counts: white, as strong as that, is as bright as that.
    const flat = document.createElement("canvas"); flat.width = big.width; flat.height = big.height;
    const fg = flat.getContext("2d"); fg.fillStyle = "#000"; fg.fillRect(0, 0, flat.width, flat.height); fg.globalCompositeOperation = "source-over";
    const bg = big.getContext("2d"); bg.setTransform(1, 0, 0, 1, 0, 0); bg.globalCompositeOperation = "source-in"; bg.fillStyle = "#fff"; bg.fillRect(0, 0, big.width, big.height);
    fg.drawImage(big, 0, 0);
    gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, false);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, flat);
    gl.generateMipmap(gl.TEXTURE_2D);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
    for (const e of [gl.TEXTURE_WRAP_S, gl.TEXTURE_WRAP_T]) gl.texParameteri(gl.TEXTURE_2D, e, gl.CLAMP_TO_EDGE);
    wets = [target(...size, gl.RGBA16F, gl.LINEAR), target(...size, gl.RGBA16F, gl.LINEAR)];
    if (was.wets.length) {
      gl.bindFramebuffer(gl.READ_FRAMEBUFFER, was.wets[0].fbo); gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, wets[0].fbo);
      gl.blitFramebuffer(0, 0, ...was.size, 0, 0, ...size, gl.COLOR_BUFFER_BIT, gl.LINEAR);
      was.wets.forEach(drop);
    }
    drop(field); field = target(canvas.width, canvas.height, gl.R16F, gl.LINEAR);
    if (old) {
      const s = rect.h / old.h;
      const go = o => { o.x = rect.x + (o.x - old.x) * s; o.y = o.top ? 0 : rect.y + (o.y - old.y) * s; o.r *= s; if (o.full) o.full *= s; return o; };
      runs.forEach(go); hangs = hangs.filter(o => !o.top).map(go); flies = []; spills = [];
    }
    damp = new Float32Array(Math.ceil(rect.w / 6) + 1);
    seedTop(!old);
  }
  function seedTop(first) {
    const n = Math.max(7, Math.round(W / (15 + 13 * u)));
    for (let i = 0; i < n; i++) {
      const h = { top: true, y: 0, x: 0, r: 0, full: 0, feed: 0, down: 0, v: 0, neck: 0, how: "wait", wait: 0, slot: (i + .5) / n, room: 1 / n };
      again(h, first ? luck(0, 3.2) : luck(0, 5)); if (first && i % 3 === 0) { h.wait = luck(0, .5); h.r = h.full * .75; }
      hangs.push(h);
    }
  }
  function again(h, wait) {
    h.x = (h.slot + luck(-.42, .42) * h.room) * W; h.full = luck(2.1, 3.7) * Math.max(u, .9); h.r = h.full * .15; h.feed = luck(.18, .6);
    h.down = 0; h.v = 0; h.how = "wait"; h.wait = wait;
  }
  /* Whether there is letter at that place. */
  function solid(x, y) {
    const i = Math.floor(x - word.x), j = Math.floor(y - word.y);
    return i >= 0 && j >= 0 && i < maskOf.w && j < maskOf.h && maskOf.a[(j * maskOf.w + i) * 4 + 3] > 127;
  }
  /* How far a falling drop is drawn out behind itself. */
  const tail = f => Math.min(Math.abs(f.vy) * .016, f.r * 3.4) * Math.sign(f.vy);
  const fly = (x, y, vx, vy, r) => { if (flies.length < 60) flies.push({ x, y, vx, vy, r }); };

  let marks = [];
  function step(dt) {
    time += dt;
    for (const h of hangs) {
      const near = h.top ? Math.exp(-(((h.x - mouse.x) / 90) ** 2)) : 0;
      if (h.how === "wait") { h.wait -= dt * (1 + 9 * near); if (h.wait <= 0) h.how = "swell"; continue; }
      if (h.how === "swell") {
        if (h.top) h.r += h.full * h.feed * (1 + 4 * near) * dt; else { h.r -= .05 * h.r * dt; h.age += dt; if (h.r < .55 * u) h.dead = true; }
        h.down = h.r * (h.top ? 1.0 : .45); if (h.r >= h.full) { h.how = "stretch"; h.neck = h.r * .8; h.v = 6; }
      } else if (h.how === "stretch") {
        // Its neck still carries it, less and less; then the thread snaps.
        h.v += (HEAVY * .30 * (1 - .55 * h.neck / h.full)) * dt; h.down += h.v * dt; h.neck -= (h.neck * 2.2 + h.full * .75) * dt;
        const x = h.x, y = h.y + h.down;
        if (h.neck < .5 || solid(x, y + h.r)) {
          fly(x, y, 0, h.v, h.r * .94);
          if (Math.random() < .5) fly(x + luck(-1, 1), y - h.r * 2.6, luck(-5, 5), h.v * .4, h.r * luck(.22, .36));
          h.back = h.down * .62; h.how = "recoil";
        }
      } else if (h.how === "recoil") {
        h.back -= (h.back * 13 + 24) * dt;
        if (h.back <= 0) { if (h.top) again(h, luck(.3, 5)); else h.dead = true; }
      }
    }
    for (const f of flies) {
      const y0 = f.y; f.vy += HEAVY * dt; f.y += f.vy * dt; f.x += f.vx * dt;
      if (drink && f.y > drink.top(f.x) && y0 < drink.foot) { drink.take(f.x, f.r, f.vy); f.dead = true; continue; }
      if (floor && f.x > floor.l && f.x < floor.r && y0 <= floor.y && f.y >= floor.y) {
        spills.push({ x: f.x, r: f.r, age: 0 }); f.dead = true;
        if (f.r > 1.4 * u) for (let i = 0; i < 2; i++) fly(f.x, floor.y - 2, luck(30, 90) * (i ? 1 : -1), -luck(90, 190), f.r * luck(.18, .3));
        continue;
      }
      if (f.y > H + 40) { f.dead = true; continue; }
      if (f.y < word.y || y0 > word.y + word.h) continue;
      for (let y = Math.max(y0, word.y); y <= f.y; y++) if (solid(f.x, y) && !solid(f.x, y - 2)) {
        f.dead = true; land(f.x, y, f.r, f.vy, tail(f)); break;
      }
    }
    for (const b of runs) {
      const c = Math.min(damp.length - 1, Math.max(0, Math.floor((b.x - word.x) / 6))), wet = damp[c] > time;
      const drag = .55 + .75 * Math.sin(b.y * .045 + b.seed) * Math.sin(b.y * .013 + b.seed * 3);
      const want = Math.max(0, b.r / u - .95) * 26 * u * Math.max(.12, drag) * (wet ? 1.7 : 1);
      b.v += (want - b.v) * Math.min(1, 5 * dt);
      const x0 = b.x, y0 = b.y, way = b.v * dt;
      b.behind *= Math.exp(-dt * 26); b.hit *= Math.exp(-dt * 7);
      if (b.goal > b.r) b.r += (b.goal - b.r) * Math.min(1, 12 * dt); if (b.goal - b.r < .1) b.goal = 0;
      b.y += way; b.turn += luck(-1, 1) * 5 * dt - b.turn * 2 * dt;
      b.x += b.turn * way * .5;
      if (!solid(b.x + b.r * .8, b.y)) b.x -= way * .7; if (!solid(b.x - b.r * .8, b.y)) b.x += way * .7;
      b.r -= way * (wet ? .0045 : .0105); b.still = way < .02 ? b.still + dt : 0;
      if (b.r < .95 * u || b.still > 2) { b.dead = true; marks.push(b.x, b.y, b.r * 1.05, b.x, b.y, b.r * 1.05); continue; }
      marks.push(x0, y0, b.r * .82, b.x, b.y, b.r * .82); damp[c] = time + 7;
      if (!solid(b.x, b.y + 1)) {
        b.dead = true; const y = b.y;
        const other = hangs.find(h => !h.top && h.how === "swell" && Math.abs(h.x - b.x) < 5 * u && Math.abs(h.y - y) < 6 * u);
        if (other) { other.r = Math.hypot(other.r, b.r * .8); other.x += (b.x - other.x) * .3; }
        else hangs.push({ top: false, x: b.x, y, r: b.r * .95, full: luck(2.4, 3.3) * u, down: 0, v: 0, neck: 0, how: "swell", age: 0 });
      }
    }
    for (const s of spills) { s.age += dt; if (s.age > 3.6) s.dead = true; }
    const alive = o => !o.dead; hangs = hangs.filter(alive); flies = flies.filter(alive); runs = runs.filter(alive); spills = spills.filter(alive);
  }
  function land(x, y, r, v, behind) {
    const other = runs.find(b => Math.abs(b.x - x) < r + b.r && Math.abs(b.y - y) < 3 * r);
    marks.push(x, y + r * .3, r * 1.25, x, y + r * .5, r * 1.1);
    if (other) other.goal = Math.min(Math.hypot(Math.max(other.r, other.goal), r), 4.6 * u);
    else if (runs.length < 60 && r > .8 * u) runs.push({ x, y, from: y, behind, hit: 1, v: v * .04, r, goal: 0, turn: 0, seed: luck(0, 9), still: 0 });
    if (v > 250 && r > 1.3 * u) for (const side of [-1, 1]) if (Math.random() < .7) fly(x + side * r * .6, y - 2, side * luck(20, 80), -luck(50, 150), r * luck(.16, .3));
  }

  function shapes() {
    const s = [], add = (ax, ay, ar, bx, by, br) => { if (s.length < MOST * 6) s.push(ax, ay, Math.max(ar, .35), bx, by, Math.max(br, .35)); };
    for (const h of hangs) {
      if (h.how === "wait") continue;
      const y = h.y + h.down;
      if (h.how === "swell") { add(h.x, h.y, h.r * (h.top ? 1.15 : .9), h.x, y, h.r); if (h.top) add(h.x - h.r * 1.7, 0, h.r * .35, h.x + h.r * 1.7, 0, h.r * .35); }
      else if (h.how === "stretch") { const mid = h.y + h.down * .5; add(h.x, h.y, h.r * .8, h.x, mid, h.neck * .55); add(h.x, mid, h.neck * .5, h.x, y - h.r * .4, h.neck * .7); add(h.x, y - h.r * .7, h.r * .55, h.x, y, h.r); }
      else add(h.x, h.y, h.full * .62 * Math.min(1, h.back / h.full), h.x, h.y + h.back, h.full * .2);
    }
    for (const f of flies) { const l = tail(f); add(f.x - f.vx * .012, f.y - l, f.r * .32, f.x, f.y, f.r); }
    // A bead's tail is what it has run since it landed, and no longer; what still comes down behind it sinks into it. Where it hit
    // it spreads for a moment.
    for (const b of runs) {
      const ran = b.y - b.from, l = Math.min(b.r * 2.4 + Math.min(b.v * .06, 3 * b.r), ran), wide = b.r * 1.1 * Math.sin(Math.PI * Math.sqrt(b.hit));
      if (b.behind > l) add(b.x, b.y - b.behind, b.r * .32, b.x, b.y, b.r); else add(b.x - b.turn, b.y - l, b.r * .6, b.x, b.y, b.r);
      if (wide > .5) add(b.x - wide, b.from + b.r * .25, b.r * .42, b.x + wide, b.from + b.r * .25, b.r * .42);
    }
    for (const p of spills) { const k = Math.min(1, p.age * 7), thin = Math.max(0, 1 - p.age / 3.6), w = p.r * (1.2 + 2.4 * k); add(p.x - w, floor.y, p.r * .42 * thin, p.x + w, floor.y, p.r * .36 * thin); }
    return s;
  }
  function stroke(list, box, reach) {
    if (!list.length) return;
    const p = prog.thread; gl.useProgram(p.p); gl.uniform4f(p.at.box, ...box); gl.uniform1f(p.at.reach, reach);
    gl.bindVertexArray(threads); gl.bindBuffer(gl.ARRAY_BUFFER, buf);
    for (let i = 0; i < list.length; i += MOST * 6) {
      const part = new Float32Array(list.slice(i, i + MOST * 6));
      gl.bufferSubData(gl.ARRAY_BUFFER, 0, part); gl.drawArraysInstanced(gl.TRIANGLE_STRIP, 0, 4, part.length / 6);
    }
  }
  const bind = (at, i, tex) => { gl.activeTexture(gl.TEXTURE0 + i); gl.bindTexture(gl.TEXTURE_2D, tex); gl.uniform1i(at, i); };
  function soak(dt) {
    const [from, to] = wets, k = size[1] / word.h, p = prog.soak;
    gl.disable(gl.BLEND); gl.viewport(0, 0, ...size); gl.bindFramebuffer(gl.FRAMEBUFFER, to.fbo);
    gl.useProgram(p.p); bind(p.at.wet, 0, from.tex); bind(p.at.mask, 1, maskTex);
    gl.uniform2f(p.at.size, ...size); gl.uniform1f(p.at.dt, dt * Math.max(1, (u * k) ** 1.2 * .8));
    const r = mouse.rub; gl.uniform1f(p.at.rubs, r ? 8.5 * u * k : 0);
    if (r) gl.uniform4f(p.at.rub, (r[0] - word.x) * k, (r[1] - word.y) * k, (r[2] - word.x) * k, (r[3] - word.y) * k);
    mouse.rub = null;
    gl.bindVertexArray(quad); gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
    if (marks.length) {
      gl.enable(gl.BLEND); gl.blendEquation(gl.MAX); gl.blendFunc(gl.ONE, gl.ONE); gl.colorMask(true, false, false, false);
      // This picture has y going down, so it is laid the other way round.
      stroke(marks, [word.x, word.y + word.h, word.w, -word.h], 1.7); marks = [];
      gl.colorMask(true, true, true, true); gl.blendEquation(gl.FUNC_ADD);
    }
    wets = [to, from];
  }
  function draw() {
    gl.viewport(0, 0, canvas.width, canvas.height); gl.bindFramebuffer(gl.FRAMEBUFFER, field.fbo); gl.clear(gl.COLOR_BUFFER_BIT);
    gl.enable(gl.BLEND); gl.blendFunc(gl.ONE, gl.ONE); stroke(shapes(), [0, 0, W, H], 2); gl.disable(gl.BLEND);
    gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    const p = prog.look; gl.useProgram(p.p); bind(p.at.liquid, 0, field.tex); bind(p.at.wet, 1, wets[0].tex); bind(p.at.mask, 2, maskTex);
    gl.uniform2f(p.at.view, W, H); gl.uniform4f(p.at.word, word.x, word.y, word.w, word.h);
    gl.uniform1f(p.at.time, time); gl.uniform1f(p.at.edge, 2 + .9 * u); gl.uniform1f(p.at.u, u); gl.uniform1f(p.at.near, mouse.x); gl.uniform1f(p.at.dpr, dpr);
    gl.bindVertexArray(quad); gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  }
  function turn(dt) { const n = Math.max(1, Math.ceil(dt / .009)); for (let i = 0; i < n; i++) step(dt / n); soak(dt); }

  function point(x, y, was) {
    mouse.x = x; mouse.y = y;
    if (word && was && y > word.y - 20 && y < word.y + word.h + 20) mouse.rub = mouse.rub ? [mouse.rub[0], mouse.rub[1], x, y] : [was[0], was[1], x, y];
  }
  return { init, layout, turn, draw, point, get time() { return time; }, get flies() { return flies; }, set drinker(d) { drink = d; } };
})();

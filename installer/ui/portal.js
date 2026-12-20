// The portal, as portallauncher.com draws it (portal-web/src/js/vortex.glsl, itself the launcher's
// launcher/qml/Portal/shaders/vortex.frag). One fragment is one art pixel; CSS scales the canvas up with
// crisp edges. Its frame is twelve blocks, as the site's year story draws it, and here they carry progress:
// they light clockwise from the top as the work goes, flash when it is done, and go dark in reverse when
// Portal is removed. Keep the shader alike with the site's.
"use strict";

(function () {
  const FRAG = `
precision highp float;
uniform float time, open, rush, sparks, power, glow;
uniform vec2 size, center, pointer;
uniform vec4 keep;        // left, top, right, bottom in art pixels from the centre: the words, no sparks
uniform float ceil;       // art pixels from the centre: nothing above it (the title bar)
uniform vec3 sparkColor, flashColor;
uniform float ash;        // 0..1: the frame goes grey once Portal is removed
uniform float sparse;     // 0..1: half the sparks (the light look)
uniform float rim;        // 0..1: working or removing, the lit blocks carry a bright edge; idle is the site's picture
uniform float months[12]; // how far along its crack each block is lit, 0..1
uniform float flashes[12];// a block's flash, 0..1

const float A_OUT = 30.0;
const float A_IN = 23.0;
const float TAU = 6.2831853;

float hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}
float bayer2(vec2 a) { a = floor(a); return fract(a.x * 0.5 + a.y * a.y * 0.75); }
float bayer4(vec2 a) { return bayer2(a * 0.5) * 0.25 + bayer2(a); }

vec3 ramp(float i) {
  if (i < 0.5) return vec3(0.039, 0.016, 0.086);
  if (i < 1.5) return vec3(0.098, 0.035, 0.220);
  if (i < 2.5) return vec3(0.196, 0.075, 0.431);
  if (i < 3.5) return vec3(0.357, 0.141, 0.741);
  if (i < 4.5) return vec3(0.588, 0.290, 0.961);
  if (i < 5.5) return vec3(0.839, 0.455, 1.000);
  if (i < 6.5) return vec3(1.000, 0.640, 0.950);
  return vec3(1.000, 0.930, 1.000);
}

vec3 vortex(vec2 q, vec2 ip, float hx, float t) {
  vec2 v = q - pointer * 2.6;
  float rv = length(v) / A_IN;
  float turn = atan(v.y, v.x) / TAU;
  float lr = log(rv + 0.035);
  float s1 = turn * 3.0 - lr * 1.25 + t * 0.10;
  float s2 = turn * 2.0 + lr * 0.70 - t * 0.045;
  float arm1 = abs(fract(s1) - 0.5) * 2.0;
  float arm2 = abs(fract(s2) - 0.5) * 2.0;
  float core = 1.0 - smoothstep(0.0, 1.0, rv);
  float b = core * 0.66 + arm1 * (0.16 + 0.26 * rv) + arm2 * 0.09;
  b *= mix(0.5, 1.0, smoothstep(0.0, 7.0, A_IN - hx));
  b *= 0.18 + 0.82 * power;
  float idx = clamp(floor(b * 7.2 + bayer4(ip) * 0.95 - 0.1), 0.0, 6.0);
  if (rv < 0.075 && power > 0.05) idx = 7.0;
  return ramp(idx);
}

float blockAt(float ang) { return mod(floor(mod(ang + 1.5707963, TAU) / 0.5235988), 12.0); }
float litOf(float m) { float v = 0.0; for (int k = 0; k < 12; k++) if (float(k) == m) v = months[k]; return v; }
float flashOf(float m) { float v = 0.0; for (int k = 0; k < 12; k++) if (float(k) == m) v = flashes[k]; return v; }

vec3 frame(vec2 q, vec2 ip, float hx, float ang, float r, float t) {
  float side = floor(ang / 1.0471976 + 0.5);
  float sa = side * 1.0471976;
  vec2 n = vec2(cos(sa), sin(sa));
  float lit = dot(n, vec2(-0.447, -0.894)) * 0.5 + 0.5;
  float along = dot(q, vec2(-n.y, n.x));
  float depth = hx - A_IN;
  float m = blockAt(ang);
  float on = litOf(m);
  if (on < 0.02) on = 0.0; // a block only starting (or almost drained) is still stone

  float blot = hash12(floor(ip / 3.0) + side * 13.0);
  float fleck = hash12(ip + 91.0);
  float tone = blot < 0.4 ? 0.0 : blot < 0.82 ? 1.0 : 2.0;
  if (fleck > 0.9) tone += on > 0.0 ? 2.0 : 0.0;
  else if (fleck < 0.16) tone -= 1.0;
  tone = clamp(tone + floor(lit * 2.99) - 1.0 - (on > 0.0 ? 0.0 : 2.0), 0.0, 4.0);
  // working: a block not yet lit is flat stone, its shape still there (in the dark a step up, so the frame keeps
  // its outline against the window)
  if (on <= 0.0 && rim > 0.0) tone = glow > 0.5 ? 2.0 : 1.0;
  vec3 c = tone < 0.5 ? vec3(0.031, 0.020, 0.059)
         : tone < 1.5 ? vec3(0.067, 0.043, 0.125)
         : tone < 2.5 ? vec3(0.110, 0.071, 0.220)
         : tone < 3.5 ? vec3(0.176, 0.106, 0.384)
                      : vec3(0.310, 0.176, 0.680);
  float reach = hx * 0.57735;
  bool seam = abs(along) < 0.55 || reach - abs(along) < 0.75;
  if (seam) c = vec3(0.020, 0.012, 0.039);
  // light, working: stone not yet lit is the bar's empty track; its seams and edges a shade deeper, never dark
  float pale = on <= 0.0 && glow < 0.5 ? rim : 0.0;
  const vec3 TRACK = vec3(0.84, 0.79, 0.93);
  // a lit block has a bright outer edge, so the filled part of the frame reads as one bright arc
  if (depth > A_OUT - A_IN - 1.0 && on > 0.0) c = mix(c, lit > 0.5 ? ramp(5.0) : ramp(4.0), min(1.0, on * 1.6) * rim);
  // on the pale ground, stone not yet lit goes pale lilac, like the bar's empty track, so the lit arc reads as
  // strongly as it does in the dark
  c = mix(c, seam ? TRACK * 0.85 : TRACK, 0.9 * pale);
  if (depth < 1.0) c *= mix(0.5, 0.85, pale);

  float mid = (m + 0.5) * 0.5235988 - 1.5707963;
  float seg = depth * 0.5;
  float j0 = hash12(vec2(floor(seg), m * 7.0 + 3.0));
  float j1 = hash12(vec2(floor(seg) + 1.0, m * 7.0 + 3.0));
  float jig = (mix(j0, j1, fract(seg)) - 0.5) * 4.0;
  float da = mod(ang - mid + 3.1415927, TAU) - 3.1415927;
  float d = abs(da * r - jig);
  if (d < 1.5) {
    if (on > 0.0 && depth / (A_OUT - A_IN) <= 0.25 + 0.75 * on) {
      float pulse = fract(depth * 0.09 - t * 0.22 + m * 0.31);
      vec3 hot = pulse < 0.34 ? vec3(1.0, 0.82, 1.0) : pulse < 0.67 ? vec3(1.0, 0.36, 0.86) : vec3(0.72, 0.28, 0.96);
      c = mix(c, d < 0.75 ? hot : mix(c, vec3(0.459, 0.161, 0.800), 0.5), min(1.0, 0.35 + on * 3.0));
    } else if (d < 0.8) c = mix(vec3(0.020, 0.012, 0.039), TRACK * 0.85, 0.9 * pale);
  }
  // removed: in the dark the frame goes grey; on the pale ground it fades to the empty track, never charcoal
  c = mix(c, glow < 0.5 ? (seam ? TRACK * 0.8 : TRACK * 0.92) : vec3(dot(c, vec3(0.30, 0.55, 0.15)) * 1.1), ash);
  // the flash keeps the stone's grain: darker stone takes less of it
  return mix(c, flashColor, flashOf(m) * (0.45 + 0.4 * tone / 4.0));
}

vec4 sparksAt(vec2 ip, float r, float ang, float t) {
  vec4 acc = vec4(0.0);
  if (r < 6.0 || r > 170.0) return acc;
  for (int lane = 0; lane < 3; lane++) {
    float fl = float(lane);
    float count = 22.0 + fl * 7.0;
    float drift = t * (0.010 + 0.005 * fl);
    float turn = fract(ang / TAU + drift + 0.35 * exp(-r * 0.03));
    float slot = floor(turn * count);
    vec2 key = vec2(slot, fl * 17.0 + 5.0);
    float h1 = hash12(key);
    float h2 = hash12(key + 31.7);
    float h3 = hash12(key + 71.3);
    if (sparse > 0.5 && hash12(key + 13.1) < 0.5) continue;
    float u = fract(h1 + t * (0.022 + 0.030 * h2));
    float life = smoothstep(0.0, 0.08, u) * (1.0 - smoothstep(0.90, 1.0, u));
    float blink = fract(h3 * 9.0 + t * (0.5 + h2)) < 0.22 ? 0.45 : 1.0;
    float angle0 = (slot + 0.5 + (h3 - 0.5) * 0.5) / count - drift;
    for (int tail = 0; tail < 2; tail++) {
      float ut = u - float(tail) * 0.012;
      float rs = mix(150.0, 7.0, ut * ut);
      float as = (angle0 - 0.35 * exp(-rs * 0.03)) * TAU;
      vec2 sp = floor(rs * vec2(cos(as), sin(as)));
      if (sp == ip) {
        float a = life * blink * (0.4 + 0.6 * u) * (tail == 0 ? 1.0 : 0.4);
        vec3 c = mix(sparkColor, vec3(1.0, 0.80, 0.98), u * u * glow);
        acc = max(acc, vec4(c * a, a));
      }
    }
  }
  return acc;
}

void main() {
  vec2 ip = floor(vec2(gl_FragCoord.x, size.y - gl_FragCoord.y) - center);
  vec2 q = ip + 0.5;
  float r = length(q);
  float ang = atan(q.y, q.x);
  vec2 a = abs(q);
  float hx = max(a.x, a.x * 0.5 + a.y * 0.8660254);
  float t = floor(time * 12.0) / 12.0 + rush;

  vec4 col = vec4(0.0);
  bool onFrame = false;
  if (hx <= A_IN) {
    col = vec4(vortex(q, ip, hx, t), 1.0);
  } else if (hx <= A_OUT) {
    col = vec4(frame(q, ip, hx, ang, r, t), 1.0);
    onFrame = true;
  } else if (hx <= A_OUT + 1.0) {
    float edgePale = glow < 0.5 ? max(rim * (litOf(blockAt(ang)) < 0.02 ? 1.0 : 0.0), ash) : 0.0;
    col = vec4(mix(vec3(0.016, 0.010, 0.031), vec3(0.84, 0.79, 0.93) * 0.85, 0.9 * edgePale), 1.0);
    onFrame = true;
  } else {
    float g = 1.0 - (hx - A_OUT - 1.0) / 15.0;
    float halo = glow * power;
    bool inWords = ip.x > keep.x && ip.x < keep.z && ip.y > keep.y && ip.y < keep.w;
    if (g > 0.0 && halo > 0.05 && !inWords && bayer4(ip) < g * g * 0.85 * halo) {
      float ga = 0.10 + 0.22 * g;
      col = vec4(0.40, 0.14, 0.78, 1.0) * ga;
    }
  }
  bool words = (ip.x > keep.x && ip.x < keep.z && ip.y > keep.y && ip.y < keep.w) || ip.y < ceil;
  if (!onFrame && !words && sparks > 0.0) {
    vec4 s = sparksAt(ip, r, ang, time + rush * 6.0) * sparks;
    col = col * (1.0 - s.a) + s;
  }
  if (open > 0.0) {
    float ragged = r + (bayer4(ip) - 0.5) * 2.0 + (hash12(floor(ip * 0.5)) - 0.5) * 3.0;
    // the eye opens into light, and the frame stays round it
    if (ragged < open) col = bayer4(ip) < 1.0 - ragged / max(open, 1.0) ? vec4(1.0, 0.97, 1.0, 1.0) : vec4(0.86, 0.72, 1.0, 1.0);
    else if (ragged < open + 1.5) col = vec4(1.0, 0.93, 1.0, 1.0);
    else if (ragged < open + 3.5) col = mix(col, vec4(0.90, 0.40, 1.0, 1.0), 0.75);
  }
  gl_FragColor = col;
}`;
  const VERT = "attribute vec2 p;void main(){gl_Position=vec4(p,0.,1.);}";
  const FRAME_W = 62, FRAME_H = 71.4;
  const A_IN_PX = 23; // A_IN in the shader

  // What the portal is doing. The page sets a mode and a value; the portal eases its blocks there itself.
  //   idle         every block lit
  //   work  p      blocks lit clockwise from the top up to p; the swirl gathers strength with it
  //   done         all lit, a flash runs round once
  //   remove p     blocks go dark in reverse up to p
  //   out          dark frame, embers in the eye
  //   open         the eye opens into light out to the frame, which stays (Open Portal)
  class Portal {
    constructor(stage) {
      this.stage = stage;
      this.canvas = stage.querySelector("canvas");
      this.stills = stage.querySelectorAll(".portal__still");
      this.gl = null;
      this.mode = "idle";
      this.p = 0;
      this.lit = new Float32Array(12).fill(1);
      this.flash = new Float32Array(12);
      this.power = 1;
      this.open = 0;
      this.rush = 0;
      this.aim = [0, 0];
      this.lean = [0, 0];
      this.t0 = performance.now();
      this.last = -1;
      this.prev = 0;
      this.still_ = false; // reduced motion
      this.light = false;
      this.sparks = 1;
      this.place = { x: 0, y: 0, cell: 4, keep: null };
    }

    setLook({ light, still }) {
      this.light = !!light;
      this.still_ = !!still;
      this.stage.classList.toggle("is-light", this.light);
      this.dirty = true;
      this.wake();
    }

    // x, y: the centre of the portal in the stage's CSS pixels; cell: CSS pixels per art pixel;
    // keep: [left, top, right, bottom] in CSS pixels where there are words and no sparks.
    layout(place) {
      this.place = place;
      const { x, y, cell, keep } = place;
      const w = this.stage.clientWidth, h = this.stage.clientHeight;
      if (!w || !h || !cell) return;
      const l = Math.ceil(x / cell) + 1, t = Math.ceil(y / cell) + 1;
      const r = Math.ceil((w - x) / cell) + 1, b = Math.ceil((h - y) / cell) + 1;
      this.cx = l;
      this.cy = t;
      this.keep = keep ? [(keep[0] - x) / cell, (keep[1] - y) / cell, (keep[2] - x) / cell, (keep[3] - y) / cell] : [0, 0, 0, 0];
      this.ceil = place.ceil != null ? (place.ceil - y) / cell : -1e4;
      if (this.canvas.width !== l + r) this.canvas.width = l + r;
      if (this.canvas.height !== t + b) this.canvas.height = t + b;
      Object.assign(this.canvas.style, {
        left: x - l * cell + "px",
        top: y - t * cell + "px",
        width: (l + r) * cell + "px",
        height: (t + b) * cell + "px",
      });
      // the still is the frame and its halo, 98 x 110 art pixels with the centre at 49, 55 (dev/stills.html)
      for (const still of this.stills)
        Object.assign(still.style, {
          left: x - 49 * cell + "px",
          top: y - 55 * cell + "px",
          width: 98 * cell + "px",
          height: 110 * cell + "px",
        });
      this.gl?.viewport(0, 0, l + r, t + b);
      this.dirty = true;
      this.wake();
    }

    set(mode, p = 0) {
      if (mode === this.mode && p === this.p) return;
      const was = this.mode;
      this.mode = mode;
      this.p = Math.max(0, Math.min(1, p));
      if (mode === "done" && was !== "done") this.flashAt = performance.now();
      if (mode === "open" && was !== "open") this.openAt = performance.now();
      this.dirty = true;
      this.wake();
    }

    // Resolves true once the portal draws live, false when this machine cannot: the still stays.
    start() {
      return (this.started ??= new Promise((done) => {
        const canvas = this.canvas;
        let gl = null;
        try {
          gl = canvas.getContext("webgl", {
            alpha: true, premultipliedAlpha: true, antialias: false, depth: false, stencil: false,
            powerPreference: "low-power", failIfMajorPerformanceCaveat: !Portal.software,
          });
        } catch (e) { gl = null; }
        if (!gl) return done(false);
        const par = gl.getExtension("KHR_parallel_shader_compile");
        const sh = (type, src) => { const s = gl.createShader(type); gl.shaderSource(s, src); gl.compileShader(s); return s; };
        const build = () => {
          const p = gl.createProgram(), f = sh(gl.FRAGMENT_SHADER, FRAG);
          gl.attachShader(p, sh(gl.VERTEX_SHADER, VERT));
          gl.attachShader(p, f);
          gl.bindAttribLocation(p, 0, "p");
          gl.linkProgram(p);
          return [p, f];
        };
        let [pr, fs] = build();
        const use = () => {
          gl.useProgram(pr);
          gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
          gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 3, -1, -1, 3]), gl.STATIC_DRAW);
          gl.enableVertexAttribArray(0);
          gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
          const at = pr;
          this.u = new Proxy({}, { get: (o, k) => (o[k] ??= gl.getUniformLocation(at, k)) });
          this.gl = gl;
        };
        const ready = () => {
          if (!gl.getProgramParameter(pr, gl.LINK_STATUS)) {
            console.warn(gl.getShaderInfoLog(fs) || gl.getProgramInfoLog(pr));
            return done(false);
          }
          use();
          canvas.addEventListener("webglcontextlost", (e) => {
            e.preventDefault();
            this.gl = null;
            this.stage.classList.remove("is-live");
          });
          canvas.addEventListener("webglcontextrestored", () => {
            [pr, fs] = build();
            if (!gl.getProgramParameter(pr, gl.LINK_STATUS)) return;
            use();
            this.layout(this.place);
            this.stage.classList.add("is-live");
          });
          document.addEventListener("visibilitychange", () => this.wake());
          if (matchMedia("(hover: hover)").matches)
            addEventListener("pointermove", (e) => {
              if (this.still_) return;
              const r = this.stage.getBoundingClientRect();
              const { x, y } = this.place;
              this.aim = [
                Math.max(-1, Math.min(1, (e.clientX - r.left - x) / (r.width / 2))),
                Math.max(-1, Math.min(1, (e.clientY - r.top - y) / (r.height / 2))),
              ];
            }, { passive: true });
          this.layout(this.place);
          // draw the first frame before showing it, so the still and the live one meet exactly
          this.draw(11, 0);
          requestAnimationFrame(() => this.stage.classList.add("is-live"));
          this.wake();
          done(true);
        };
        const look = () => (!par || gl.getProgramParameter(pr, par.COMPLETION_STATUS_KHR) ? ready() : requestAnimationFrame(look));
        look();
      }));
    }

    wake() {
      if (this.gl && !this.raf) {
        clearTimeout(this.nap);
        this.nap = 0;
        this.raf = requestAnimationFrame((t) => this.frame(t));
      }
    }

    // Where the blocks are going, and how strong the swirl is, for the mode.
    targets(now) {
      const T = new Float32Array(12);
      let power = 1;
      const p = this.p;
      switch (this.mode) {
        case "work":
          for (let k = 0; k < 12; k++) T[k] = Math.max(0, Math.min(1, p * 12 - k));
          power = 0.3 + 0.7 * p;
          break;
        case "hold":
        case "remove":
          for (let k = 0; k < 12; k++) T[k] = 1 - Math.max(0, Math.min(1, p * 12 - (11 - k)));
          power = 1 - 0.85 * p;
          break;
        case "out":
          power = 0.1;
          break;
        case "dim":
          // didn't open: the frame keeps its colour and the swirl burns low, no sparks
          T.fill(1);
          power = 0.2;
          break;
        default:
          T.fill(1);
          // done: the swirl surges past full strength with the flash, and settles
          if (this.mode === "done" && this.flashAt && !this.still_ && !Portal.snap) {
            // the same clock as flashAt (a frame's own timestamp can run apart from it)
            const e = Math.max(0, performance.now() - this.flashAt);
            power = 1 + 0.15 * (e < 120 ? e / 120 : Math.max(0, 1 - (e - 120) / 400));
          }
      }
      return [T, power];
    }

    frame(now) {
      this.raf = 0;
      if (!this.gl || document.hidden) return;
      const dt = Math.min(0.1, this.prev ? (now - this.prev) / 1000 : 0.016);
      this.prev = now;
      const t = this.still_ ? 11 : 11 + (now - this.t0) / 1000;
      const step = Math.floor(t * 12);

      // ease the blocks and the swirl toward where the mode wants them
      const [T, power] = this.targets(now);
      // snap (the screenshot tool): every change lands at once, while time still runs
      const snap = this.still_ || Portal.snap;
      const k = snap ? 1 : 1 - Math.exp(-dt / 0.07);
      let moving = false;
      for (let i = 0; i < 12; i++) {
        const d = T[i] - this.lit[i];
        // filling follows closely; draining (Install pressed) is a quick sweep
        this.lit[i] = Math.abs(d) < 0.01 ? T[i] : this.lit[i] + d * k;
        if (this.lit[i] !== T[i]) moving = true;
      }
      const dp = power - this.power;
      const surge = this.mode === "done" && this.flashAt;
      this.power = Math.abs(dp) < 0.002 || surge ? power : this.power + dp * (snap ? 1 : 1 - Math.exp(-dt / 0.25));
      if (this.power !== power) moving = true;
      // removed: the frame greys over half a second
      const ashTo = this.mode === "out" ? 1 : 0;
      this.ash = this.ash ?? 0;
      const da = ashTo - this.ash;
      this.ash = Math.abs(da) < 0.01 || snap ? ashTo : this.ash + da * (1 - Math.exp(-dt / 0.18));
      if (this.ash !== ashTo) moving = true;
      // the working edge comes and goes over a quarter second
      // (light, removed: it stays on, so the drained stone stays the pale track while the ash comes in; no block
      // is lit there, so no edge shows)
      const rimTo = this.mode === "work" || this.mode === "remove" || (this.mode === "out" && this.light) ? 1 : 0;
      this.rim = this.rim ?? 0;
      const dr = rimTo - this.rim;
      this.rim = Math.abs(dr) < 0.01 || snap ? rimTo : this.rim + dr * (1 - Math.exp(-dt / 0.12));
      if (this.rim !== rimTo) moving = true;

      // the flash runs round the frame once, from the top, block after block
      this.flash.fill(0);
      if (this.flashAt && !snap) {
        const e = Math.max(0, performance.now() - this.flashAt);
        for (let i = 0; i < 12; i++) {
          const x = (e - i * 40) / 420;
          if (x > 0 && x < 1) this.flash[i] = Math.pow(1 - x, 2);
        }
        if (e < 12 * 40 + 520) moving = true;
        else this.flashAt = 0;
      }

      // Open Portal: the opening eats outward and the swirl rushes
      if (this.mode === "open") {
        const e = snap ? 1e4 : now - this.openAt;
        const x = Math.min(1, e / 760);
        const ease = x * x * (3 - 2 * x);
        this.open = ease * (A_IN_PX - 2);
        this.rush = ease * 1.6;
        if (x < 1) moving = true;
      } else if (this.open) {
        // a portal that didn't open closes again, gently
        const c = snap ? 1 : 1 - Math.exp(-dt / 0.12);
        this.open = this.open < 0.05 ? 0 : this.open - this.open * c;
        this.rush = this.rush < 0.01 ? 0 : this.rush - this.rush * c;
        moving = true;
      }

      for (const i of [0, 1]) this.lean[i] += (this.aim[i] - this.lean[i]) * 0.12;
      if (Math.abs(this.aim[0] - this.lean[0]) + Math.abs(this.aim[1] - this.lean[1]) > 0.01) moving = true;

      if (moving || step !== this.last || this.dirty) {
        this.last = step;
        this.dirty = false;
        this.draw(t, this.rush);
      }
      if (moving) this.wake();
      else if (!this.still_)
        this.nap = setTimeout(() => { this.nap = 0; this.wake(); }, Math.max(0, ((step + 1) / 12 - t) * 1000 - 3));
    }

    draw(t, rush) {
      const { gl, u, canvas: c } = this;
      gl.uniform1f(u.time, t);
      gl.uniform1f(u.open, this.open);
      gl.uniform1f(u.rush, rush);
      gl.uniform1f(u.sparks, this.mode === "out" || this.mode === "dim" ? 0 : this.sparks);
      gl.uniform1f(u.power, this.power);
      gl.uniform1f(u.glow, this.light ? 0 : 1);
      gl.uniform3fv(u.sparkColor, this.light ? [0.627, 0.125, 0.541] : [1.0, 0.31, 0.847]);
      // in the light look the flash is the portal's violet, not white, which reads as dust on a pale ground
      // on the pale ground the flash is the cracks' hot magenta: a pale flash would read as the frame emptying
      gl.uniform3fv(u.flashColor, this.light ? [0.95, 0.38, 0.88] : [1.0, 0.914, 1.0]);
      gl.uniform1f(u.ash, this.ash || 0);
      gl.uniform1f(u.sparse, this.light ? 1 : 0);
      gl.uniform1f(u.rim, this.rim || 0);
      gl.uniform2f(u.center, this.cx, this.cy);
      gl.uniform2f(u.size, c.width, c.height);
      gl.uniform2f(u.pointer, this.lean[0], this.lean[1]);
      gl.uniform4f(u.keep, ...this.keep);
      gl.uniform1f(u.ceil, this.ceil);
      gl.uniform1fv(u["months[0]"], this.lit);
      gl.uniform1fv(u["flashes[0]"], this.flash);
      gl.clearColor(0, 0, 0, 0);
      gl.clear(gl.COLOR_BUFFER_BIT);
      gl.drawArrays(gl.TRIANGLES, 0, 3);
    }
  }

  Portal.FRAME_W = FRAME_W;
  Portal.FRAME_H = FRAME_H;
  window.Portal = Portal;
})();

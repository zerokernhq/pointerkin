import * as THREE from "three";

// The public action and pet order follows core/kin.h. Local +Z is forward.
const [
  IDLE,
  WALK,
  RUN,
  SIT,
  LOADING,
  LIE_DOWN,
  SLEEP,
  WAKE,
  PAW_LEFT,
  PAW_RIGHT,
  PAW_BOTH,
  SPIN,
  PURR,
  STRETCH,
  MEOW,
  ROLL,
] = Array.from({ length: 16 }, (_, i) => i);
const { sin, cos, PI, max, min } = Math,
  TAU = PI * 2;
const ink = 0x261e30,
  milk = 0xfff4df,
  rose = 0xed9393;
const { abs, sqrt } = Math;
const ramp = (a, b, t) => ease((t - a) / (b - a));
const gate = (a, b, c, d, t) => ramp(a, b, t) * (1 - ramp(c, d, t));
function ease(p) {
  p = max(0, min(1, p));
  return p * p * (3 - 2 * p);
}
// Capture the displayed pose when an action changes. A second action can
// interrupt the first fade without snapping back to an old keyframe.
function createBlend() {
  const pose = Object.create(null),
    from = Object.create(null);
  let previousPet = -1,
    previousAction = -1,
    start = 0,
    factor = 1,
    duration = 0;
  function begin(pet, action, time, live) {
    if (!live || previousPet !== pet || time < start) {
      start = time;
      duration = 0;
    } else if (previousAction !== action) {
      Object.assign(from, pose);
      start = time;
      duration = action === SIT ? 0.27 : action >= PAW_LEFT ? 0.085 : 0.16;
    }
    factor = duration ? ease((time - start) / duration) : 1;
    previousPet = live ? pet : -1;
    previousAction = action;
  }
  function mix(key, value) {
    pose[key] = factor === 1 ? value : from[key] + (value - from[key]) * factor;
    return pose[key];
  }
  return { begin, mix };
}

function group(parent, x = 0, y = 0, z = 0) {
  const g = new THREE.Group();
  g.position.set(x, y, z);
  parent.add(g);
  return g;
}

// The drawing resources belong to this canvas. Color, shape and lighting
// differences between pets do not require duplicating all the geometry.
function shapes() {
  const mats = new Map(),
    geometry = new Set();
  function own(g) {
    geometry.add(g);
    return g;
  }
  const sphere = own(new THREE.SphereGeometry(1, 18, 12));
  const small = own(new THREE.SphereGeometry(1, 10, 7));
  const ear = own(new THREE.SphereGeometry(1, 18, 13));
  const verts = ear.attributes.position;
  for (let i = 0; i < verts.count; i++) {
    const y = verts.getY(i),
      width = 1 - 0.62 * y;
    verts.setXYZ(i, verts.getX(i) * width, y, verts.getZ(i) * width);
  }
  ear.computeVertexNormals();
  function material(color) {
    if (!mats.has(color)) {
      const material = new THREE.MeshPhongMaterial({
        color,
        specular: 0x171727,
        shininess: 26,
      });
      mats.set(color, material);
    }
    return mats.get(color);
  }
  function oval(parent, color, x, y, z, w, h, d, shape) {
    const mesh = new THREE.Mesh(
      shape ?? (max(w, h, d) < 6 ? small : sphere),
      material(color),
    );
    mesh.position.set(x, y, z);
    mesh.scale.set(w, h, d);
    parent.add(mesh);
    return mesh;
  }
  function dispose() {
    geometry.forEach((g) => g.dispose());
    mats.forEach((m) => m.dispose());
  }
  return { oval, ear, own, material, dispose };
}

function contact(scene) {
  const disc = document.createElement("canvas");
  disc.width = disc.height = 96;
  const ctx = disc.getContext("2d");
  const blur = ctx.createRadialGradient(48, 48, 0, 48, 48, 48);
  blur.addColorStop(0, "#24203c85");
  blur.addColorStop(0.46, "#24203c54");
  blur.addColorStop(1, "#24203c00");
  ctx.fillStyle = blur;
  ctx.fillRect(0, 0, 96, 96);
  const shadow = new THREE.Mesh(
    new THREE.PlaneGeometry(2, 2),
    new THREE.MeshBasicMaterial({
      map: new THREE.CanvasTexture(disc),
      transparent: true,
      depthWrite: false,
    }),
  );
  shadow.rotation.x = -PI / 2;
  scene.add(shadow);
  return shadow;
}

// Bake markings and a short fringe into local mesh coordinates. The
// markings follow the coat as the head, chest and haunches articulate.
function coat(shape, dark, part, segments, tufts) {
  const geometry = shape.own(
    new THREE.SphereGeometry(1, segments, segments / 2),
  );
  const p = geometry.attributes.position;
  const color = new THREE.Color(),
    light = new THREE.Color(dark ? 0x494859 : 0xffebc2),
    mark = new THREE.Color(dark ? 0x11121a : 0xa94316);
  const colors = [];
  let seed = 397;
  const sample = () =>
    (seed = (Math.imul(1664525, seed) + 1013904223) >>> 0) / 4294967296;
  for (let i = 0; i < p.count; i++) {
    let x = p.getX(i),
      y = p.getY(i),
      z = p.getZ(i);
    const a = abs(x),
      noise = (sample() - 0.5) * 0.06;
    let pale = 0,
      band = 0,
      occlusion = 1;
    if (part === "face") {
      // Broad cheekbones taper to a small chin below the whisker pads.
      const contour =
        1 +
        0.07 * Math.exp(-((y + 0.27) ** 2) / 0.07) -
        0.17 * ramp(-0.4, -1, y);
      p.setX(i, x * contour);
      const stripe = a - 0.24 * y * y + noise + 0.025 * sin(11 * y);
      const forehead = max(
        ramp(0.1, 0, abs(stripe - 0.17)),
        ramp(0.09, 0, abs(stripe - 0.47)),
        ramp(0.09, 0, a),
      );
      const temple = abs(y - 0.23 * (0.83 - z) + 0.12 + noise);
      const cheek = max(
        ramp(0.09, 0, temple),
        ramp(0.105, 0, abs(temple - 0.23)),
      );
      band = max(
        forehead * ramp(0.25, 0.58, y),
        cheek * ramp(0.71, 0.94, a) * ramp(-0.4, 0.4, z),
      );
      pale = max(
        ramp(-0.1, -0.72, y + noise) * ramp(0, 0.8, z),
        0.45 * ramp(0.19, 0.02, a) * ramp(0.04, -0.28, y) * ramp(0.68, 1, z),
      );
      const socket = Math.hypot(a - 0.43, y + 0.05);
      occlusion = 1 - 0.45 * ramp(0.37, 0.15, socket) * ramp(0.45, 0.87, z);
      pale = max(
        pale,
        0.54 * gate(0.24, 0.32, 0.38, 0.53, socket) * ramp(0.4, 0.97, z),
      );
    } else if (part === "body") {
      // Torso-local +Y points toward the chest, -Z toward the spine.
      const axis = y + 0.07 * sin(8 * z + 5 * y) + noise;
      band =
        ramp(0.068, 0.015, abs(((axis + 0.9) % 0.31) - 0.15)) *
        ramp(0.55, -0.05, z);
      pale = ramp(0.26, 0.82, z + noise);
      occlusion = 1 - 0.31 * ramp(0.28, 0.82, y) - 0.25 * ramp(0.4, 0.91, z);
      p.setX(i, x * (1 - 0.07 * cos(y * 5)));
    } else if (part === "neck") {
      pale = ramp(-0.15, 0.62, z + noise);
      occlusion = 0.9 - 0.39 * ramp(-0.4, 0.82, y);
    } else {
      band = max(
        ramp(0.17, 0.012, abs(y - 0.28 + noise + 0.05 * sin(x * 5))),
        ramp(0.14, 0.012, abs(y + 0.18 + noise - 0.1 * z)),
      );
      pale = 0.5 * ramp(-0.38, -0.94, y);
      occlusion = 0.78 + 0.22 * ramp(0.87, 0.14, y);
      p.setX(i, x * (1 + 0.17 * y));
    }
    color
      .set(dark ? 0x262634 : 0xf58b39)
      .lerp(light, pale * (dark ? 0.45 : 1))
      .lerp(mark, band * (dark ? 0.3 : 0.83))
      .multiplyScalar(occlusion * (0.86 + sample() * 0.24));
    colors.push(color.r, color.g, color.b);
  }
  geometry.setAttribute("color", new THREE.Float32BufferAttribute(colors, 3));
  geometry.computeVertexNormals();
  const fur = shape.material(0xffffff);
  fur.vertexColors = true;
  const mesh = new THREE.Mesh(geometry, fur);
  if (!tufts) return mesh;
  const vertices = [],
    normals = [],
    tips = [];
  const n = new THREE.Vector3(),
    q = new THREE.Vector3(),
    v = new THREE.Vector3(),
    u = new THREE.Vector3();
  for (let i = 0; i < tufts; i++) {
    const row = Math.acos(sample() * 2 - 1) / PI;
    const j =
      Math.floor((row * segments) / 2) * (segments + 1) +
      Math.floor(sample() * segments);
    q.fromBufferAttribute(p, j);
    if (part === "face" && q.z > 0.44) continue;
    n.copy(q).normalize();
    u.set((sample() - 0.5) * 0.6, -1, part === "face" ? -0.6 : 0.2);
    v.crossVectors(u, n).normalize();
    u.crossVectors(n, v);
    const w = 0.013 + 0.023 * sample(),
      h = 0.02 + 0.037 * sample();
    const a = colors[3 * j],
      b = colors[3 * j + 1],
      c = colors[3 * j + 2];
    for (const k of [-1, 1, 0]) {
      const s = k ? 0.989 : 1 + h,
        t = k ? 0 : 0.06 + sample() * 0.045;
      vertices.push(
        q.x * s + k * w * v.x + t * u.x,
        q.y * s + k * w * v.y + t * u.y,
        q.z * s + k * w * v.z + t * u.z,
      );
      normals.push(n.x, n.y, n.z);
      const tint = k ? 1 : 1.19;
      tips.push(a * tint, b * tint, c * tint);
    }
  }
  const hair = shape.own(new THREE.BufferGeometry());
  hair.setAttribute("position", new THREE.Float32BufferAttribute(vertices, 3));
  hair.setAttribute("normal", new THREE.Float32BufferAttribute(normals, 3));
  hair.setAttribute("color", new THREE.Float32BufferAttribute(tips, 3));
  mesh.add(new THREE.Mesh(hair, fur));
  return mesh;
}

function whiskers(shape, dark) {
  const vertices = [],
    indices = [];
  for (const sign of [-1, 1]) {
    for (let j = 0; j < 3; j++) {
      const start = vertices.length / 3;
      for (let k = 0; k <= 10; k++) {
        const t = k / 10;
        const x = sign * (4.3 + t * (17 - j * 1.5));
        const y = -4.8 - j * 0.74 + (3.6 - 2.2 * j) * t - 3.3 * t * t;
        const z = 17 - 7 * t - 5 * t * t;
        const w = 0.19 - 0.13 * t;
        vertices.push(x, y - w, z, x, y + w, z);
        if (k) {
          const a = start + 2 * k;
          indices.push(a - 2, a - 1, a, a, a - 1, a + 1);
        }
      }
    }
  }
  const geo = shape.own(new THREE.BufferGeometry());
  geo.setAttribute("position", new THREE.Float32BufferAttribute(vertices, 3));
  geo.setIndex(indices);
  return new THREE.Mesh(
    geo,
    new THREE.MeshBasicMaterial({
      color: dark ? 0xe1dae1 : 0x855138,
      side: THREE.DoubleSide,
    }),
  );
}

function eyes(head, shape, dark) {
  const sockets = [],
    lids = [];
  const lid = shape.own(new THREE.TorusGeometry(3.4, 0.4, 8, 16, 1.91));
  const iris = shape.own(new THREE.SphereGeometry(1, 22, 14));
  const tint = new THREE.Color(),
    shade = new THREE.Color(dark ? 0xa24709 : 0x0d5b53),
    colors = [];
  const pos = iris.attributes.position;
  for (let i = 0; i < pos.count; i++) {
    const x = pos.getX(i),
      y = pos.getY(i);
    const edge = ramp(0.74, 1, Math.hypot(x, y));
    tint
      .set(dark ? 0xffd34f : 0x6bd6b7)
      .lerp(shade, ramp(-0.86, 0.77, y))
      .multiplyScalar(
        (1 - 0.6 * edge) * (0.94 + 0.1 * cos(Math.atan2(y, x) * 38)),
      );
    colors.push(tint.r, tint.g, tint.b);
  }
  iris.setAttribute("color", new THREE.Float32BufferAttribute(colors, 3));
  for (const sign of [-1, 1]) {
    const socket = group(head, sign * 6.95, -0.4, 12.35);
    socket.rotation.set(0.02, sign * 0.46, sign * 0.1, "YXZ");
    const eye = group(socket);
    shape.oval(eye, 0x12111a, 0, 0.11, 0, 3.98, 4.25, 1.64);
    shape.oval(eye, 0xffffff, 0, 0, 0.41, 3.66, 3.82, 1.51, iris);
    shape.oval(eye, 0x11111a, -sign * 0.14, 0.24, 1.23, 2.29, 3.35, 1.12);
    shape.oval(eye, 0xfffffd, -0.94, 1.53, 2.23, 0.82, 0.91, 0.31);
    shape.oval(eye, 0xfff8e9, 0.94, -1.39, 2.11, 0.37, 0.35, 0.2);
    const line = shape.oval(
      socket,
      dark ? 0x080810 : 0x603420,
      0,
      2,
      1.26,
      1,
      0.71,
      1,
      lid,
    );
    line.rotation.z = -PI / 2 - 0.96;
    sockets.push(eye);
    lids.push(line);
  }
  return (closed) => {
    for (const eye of sockets) {
      eye.visible = closed < 0.88;
      eye.scale.y = 1 - closed * 0.93;
    }
    for (const line of lids) line.visible = closed >= 0.88;
  };
}

function makeHead(body, shape, dark) {
  const head = group(body),
    ears = [];
  const skull = coat(shape, dark, "face", 72, 1600);
  skull.scale.set(16.3, 14, 13.75);
  head.add(skull);
  const muzzle = dark ? 0x32303a : 0xffecc8;
  const nose = dark ? 0x151320 : 0xc65e59;
  const whisker = whiskers(shape, dark);
  head.add(whisker);
  const chin = group(head, 0, -7.25, 13.28);
  shape.oval(chin, muzzle, 0, -0.91, 0, 3.37, 1.94, 2.74);
  const mouth = group(head, 0, -6.82, 14.35);
  shape.oval(mouth, 0x35121a, 0, 0, 0, 3, 3.3, 1.71);
  shape.oval(mouth, rose, 0, -1.18, 1.21, 1.96, 1.53, 1.01);
  for (const s of [-1, 1]) {
    const ear = group(head, s * 9.4, 8, -0.7);
    const outer = shape.oval(
      ear,
      dark ? 0x262431 : 0xe67c31,
      0,
      3.6,
      0,
      6.85,
      11.75,
      4.1,
      shape.ear,
    );
    outer.rotation.y = s * 0.3;
    const inner = shape.oval(
      ear,
      dark ? 0x965d70 : 0xf4a58a,
      0,
      4.7,
      1.91,
      4.8,
      8.5,
      2.46,
      shape.ear,
    );
    inner.rotation.y = s * 0.3;
    shape.oval(
      ear,
      dark ? 0x744050 : 0xe28273,
      0,
      4.85,
      2.73,
      3.14,
      5.1,
      1.9,
      shape.ear,
    ).rotation.y = s * 0.3;
    ears.push(ear);
    shape.oval(head, muzzle, s * 2.69, -4.7, 13.54, 3.93, 3.06, 3.51);
    for (let i = 0; i < 3; i++)
      shape.oval(
        head,
        dark ? 0x11121d : 0xb67454,
        s * (3.3 + i * 0.77),
        -5.12 + 0.64 * (i % 2),
        16.95 - i * 0.15,
        0.22,
        0.22,
        0.19,
      );
  }
  const snout = shape.oval(
    head,
    nose,
    0,
    -3.36,
    16.99,
    1.73,
    1.45,
    1.22,
    shape.ear,
  );
  snout.rotation.z = PI;
  shape.oval(
    head,
    dark ? 0x574b59 : 0xffaca0,
    -0.51,
    -2.84,
    18.04,
    0.47,
    0.2,
    0.13,
  );
  const blink = eyes(head, shape, dark);
  return (
    height,
    z,
    beat,
    bob,
    rest,
    happy,
    call,
    nod,
    pitch,
    tilt,
    fold,
    canBlink,
  ) => {
    head.position.set(0, height, z);
    head.rotation.set(
      pitch - 0.19 + 0.03 * bob - 0.25 * call + 0.14 * rest,
      nod,
      0.035 * sin(beat) + happy * 0.26 + tilt,
      "YXZ",
    );
    for (let i = 0; i < ears.length; i++) {
      const twitch = ramp(0.79, 1, sin(beat * 2 + i * 0.8));
      ears[i].rotation.set(
        0.08 * sin(beat + i) + fold * 0.63,
        (i ? 1 : -1) * 0.12,
        (i ? 1 : -1) * (-0.29 - 0.16 * twitch - 0.22 * rest - 0.41 * fold),
      );
    }
    blink(max(rest, happy, canBlink ? ramp(0.968, 0.993, sin(beat - 1.4)) : 0));
    mouth.visible = call > 0.03;
    mouth.scale.y = 0.18 + 0.84 * call;
    chin.position.y = -7.25 - 2.1 * call;
    whisker.rotation.x = 0.02 * bob + 0.03 * call;
  };
}
// Parallel transport a radial frame down the tail so a curled tip cannot
// flip its rings. Only vertex positions and normals change during playback.
function makeTail(body, shape, dark) {
  const rings = 36,
    sides = 12;
  const g = shape.own(new THREE.BufferGeometry());
  const points = new THREE.BufferAttribute(
    new Float32Array((rings + 1) * sides * 3),
    3,
  );
  points.setUsage(THREE.DynamicDrawUsage);
  const colors = [],
    indices = [];
  const color = new THREE.Color(),
    mark = new THREE.Color(dark ? 0x10121b : 0xa54315);
  for (let i = 0; i <= rings; i++) {
    const t = i / rings;
    const stripe = ramp(0.05, 0.77, cos(t * 28));
    color
      .set(dark ? 0x262634 : 0xf58b39)
      .lerp(mark, dark ? 0.24 * stripe : stripe * 0.94);
    if (!dark && i > 31) color.set(0xffebc2);
    for (let j = 0; j < sides; j++) {
      colors.push(color.r, color.g, color.b);
      if (i === rings) continue;
      const a = i * sides + j,
        b = i * sides + ((j + 1) % sides);
      indices.push(a, b, b + sides, b + sides, a + sides, a);
    }
  }
  g.setIndex(indices);
  g.setAttribute("position", points);
  g.setAttribute("color", new THREE.Float32BufferAttribute(colors, 3));
  const mesh = new THREE.Mesh(g, shape.material(0xffffff));
  mesh.frustumCulled = false;
  body.add(mesh);
  const path = Array.from({ length: rings + 1 }, () => new THREE.Vector3());
  const tangent = new THREE.Vector3(),
    u = new THREE.Vector3(),
    v = new THREE.Vector3();
  return (hipY, hipZ, phase, curl, run, bend) => {
    for (let i = 0; i <= rings; i++) {
      const t = i / rings;
      const flick = sin(phase * 2 - 3 * t);
      const side = 11 * t * t * sin(phase - t) + 7 * t + bend * 11 * t;
      const rise = 2 + 31 * t + 2 * sin(phase + t * 3) * t - 28 * run * t;
      const sweep = 17 * sin(2.73 * t) + 14 * run * t * t + 3 * t * t * flick;
      const wrap = sin(t * 2.05);
      path[i].set(
        side * (1 - curl) + curl * 18 * wrap,
        hipY +
          rise * (1 - curl) +
          curl * (1 - (hipY - 3.4) * ramp(0, 0.58, t) + t * t * flick * 0.5),
        hipZ -
          7 -
          sweep * (1 - curl) +
          curl * (-8.9 * sin(t * 4.2) + 19 * t * t),
      );
    }
    u.set(1, 0, 0);
    for (let i = 0; i <= rings; i++) {
      tangent
        .subVectors(path[min(i + 1, rings)], path[max(0, i - 1)])
        .normalize();
      v.crossVectors(tangent, u).normalize();
      u.crossVectors(v, tangent);
      const t = i / rings;
      const radius =
        (4.31 - 1.25 * t) * sqrt(1 - max(0, (i - rings + 4) / 4) ** 2);
      for (let j = 0; j < sides; j++) {
        const x = cos((TAU * j) / sides) * radius,
          y = sin((TAU * j) / sides) * radius;
        const p = path[i];
        points.setXYZ(
          i * sides + j,
          p.x + u.x * x + v.x * y,
          p.y + u.y * x + v.y * y,
          p.z + u.z * x + v.z * y,
        );
      }
    }
    points.needsUpdate = true;
    g.computeVertexNormals();
  };
}

function link(mesh, y1, z1, y2, z2, radius, extra) {
  const dy = y2 - y1,
    dz = z2 - z1;
  mesh.position.y = (y1 + y2) * 0.5;
  mesh.position.z = (z1 + z2) * 0.5;
  mesh.rotation.x = Math.atan2(dz, dy);
  mesh.scale.set(radius, Math.hypot(dy, dz) * 0.5 + extra, radius);
}
function makeLeg(body, shape, dark, side, front, shadow, mix, legMesh) {
  const index = (front ? 2 : 0) + Number(side > 0);
  const strideKey = "stride" + index,
    liftKey = "lift" + index,
    raisedKey = "raised" + index,
    strikeKey = "strike" + index;
  const leg = group(body, side * 6.9);
  const footprint = shadow.clone();
  footprint.material = shadow.material.clone();
  footprint.scale.set(8, 9, 1);
  leg.add(footprint);
  const upper = legMesh.clone(),
    lower = legMesh.clone();
  leg.add(upper, lower);
  const fur = dark ? 0x252532 : 0xf7a24e;
  const paw = group(leg),
    pads = group(paw);
  const pawColor = dark ? 0x21212b : milk;
  shape.oval(paw, pawColor, 0, 0.42, 0, 4.48, 3.65, 4.9);
  shape.oval(pads, rose, 0, -3.1, 0, 1.91, 0.51, 1.78);
  for (let i = -1; i <= 1; i++) {
    const depth = 3.42 - i * i * 0.57;
    shape.oval(paw, pawColor, i * 2.01, -0.43, depth, 1.98, 2.74, 2.48);
    shape.oval(pads, rose, i * 1.96, -3, depth, 0.87, 0.55, 0.88);
  }
  const elbow = shape.oval(leg, fur, 0, 0, 0, 4.26, 4.31, 4.29);
  const up = new THREE.Vector3(0, 1, 0),
    dir = new THREE.Vector3();
  const impact = group(leg);
  if (front)
    for (let i = 0; i < 7; i++) {
      const angle = (TAU * i) / 7;
      shape.oval(
        impact,
        dark ? 0xfcaa22 : 0xe25926,
        9 * sin(angle),
        1,
        9 * cos(angle),
        0.62,
        0.78,
        2.65,
      ).rotation.y = angle;
    }
  function bone(mesh, x1, y1, z1, x2, y2, z2, radius, extra) {
    mesh.position.set((x1 + x2) * 0.5, (y1 + y2) * 0.5, (z1 + z2) * 0.5);
    dir.set(x1 - x2, y1 - y2, z1 - z2);
    mesh.scale.set(radius, dir.length() * 0.5 + extra, radius);
    mesh.quaternion.setFromUnitVectors(up, dir.normalize());
  }
  return (
    height,
    z,
    step,
    walk,
    run,
    sit,
    rest,
    reach,
    raised,
    strike,
    tuck,
    airborne,
    contactPhase,
    fallen,
  ) => {
    // Cat walk is a four-beat lateral sequence. In the gallop each pair
    // lands together with a slight lead from one side.
    const a = step + (side < 0 ? PI : 0) + (front ? 0 : PI * 0.61);
    const gallop = step + (front ? 0 : PI) + side * 0.32;
    const stride = mix(strideKey, cos(a) * walk * 9 + sin(gallop) * run * 11.8);
    const lift = mix(
      liftKey,
      max(0, -sin(a)) * walk * 5 + max(0, cos(gallop)) * run * 7,
    );
    raised = mix(raisedKey, raised);
    strike = mix(strikeKey, strike);
    const y = 3.27 + lift + raised * 31 + tuck * 13 + airborne;
    const foot =
      z +
      stride +
      1.5 +
      (front
        ? reach * 14 + rest * 8 + raised * 13 + strike * 19 - tuck * 5
        : sit * 6 + rest * 4 + tuck * 6 - reach * 5);
    const kneeZ =
      (z + foot) / 2 +
      (front ? -1 : 1) * (2.25 + lift * 0.46 + rest * 3 + sit * 1.7 + tuck * 3);
    const kneeY = (height + y) * 0.5 - 5 * raised + 1.4 * strike;
    const spread = side * (13 * raised - 1.4 * strike + reach * 1.25);
    const mid = spread * 0.44;
    bone(
      upper,
      0,
      height,
      z,
      mid,
      kneeY,
      kneeZ,
      front ? 5.08 : 6.8,
      front ? 4.8 : 6.5,
    );
    bone(lower, mid, kneeY, kneeZ, spread, y, foot, 3.91, 3.82);
    elbow.position.set(mid, kneeY, kneeZ);
    paw.position.set(spread, y, foot);
    impact.visible = contactPhase > 0.47 && contactPhase < 0.81;
    if (impact.visible) {
      const fade = gate(0.47, 0.54, 0.64, 0.81, contactPhase);
      const radius = 0.8 + 0.6 * ramp(0.47, 0.81, contactPhase);
      impact.position.set(spread, 1, foot);
      impact.scale.set(radius, 1, radius);
      for (const ray of impact.children)
        ray.scale.set(0.62 * fade, 0.78 * fade, 2.65 * fade);
    }
    pads.visible = raised > 0.32 || tuck > 0.2;
    footprint.visible = y < 9 && tuck < 0.05 && !fallen;
    footprint.position.set(spread, 0.03, foot);
    footprint.material.opacity = 0.9 * ramp(9, 3.3, y);
    paw.rotation.set(
      -1.63 * raised - 0.08 * lift + 0.32 * tuck,
      0,
      side * 0.22 * raised,
    );
  };
}

function kitten(body, shape, dark, shadow, mix) {
  const torso = coat(shape, dark, "body", 48, 800);
  const neck = coat(shape, dark, "neck", 20, 250);
  body.add(torso, neck);
  const legMesh = coat(shape, dark, "leg", 16, 0);
  const legs = Array.from({ length: 4 }, (_, i) =>
    makeLeg(body, shape, dark, i % 2 ? 1 : -1, i >= 2, shadow, mix, legMesh),
  );
  const head = makeHead(body, shape, dark);
  const tail = makeTail(body, shape, dark);
  return (action, step, pulse, rest, clock, live, tuck, turn, bend) => {
    const p = step / TAU;
    const circling =
      action === SPIN
        ? gate(0, 0.1, 0.44, 0.56, p)
        : action === PURR
          ? pulse * 0.65
          : 0;
    const walk = action === WALK ? 1 : circling;
    const run = Number(action === RUN);
    const gait = circling ? step * 3 : step;
    const running = mix("running", run);
    const sit = mix("sit", Number(action === SIT || action === LOADING));
    const reach = mix(
      "reach",
      action === STRETCH ? gate(0, 0.4, 0.63, 1, p) : 0,
    );
    const happy = mix("happy", action === PURR ? pulse : 0);
    const call = mix(
      "call",
      action === MEOW ? gate(0.06, 0.36, 0.58, 0.9, p) : 0,
    );
    const wind =
      action >= PAW_LEFT && action <= PAW_BOTH
        ? gate(0, 0.22, 0.3, 0.52, p)
        : 0;
    const slam =
      action >= PAW_LEFT && action <= PAW_BOTH
        ? gate(0.3, 0.51, 0.62, 0.92, p)
        : 0;
    const pull = mix("pull", wind);
    const hit = mix("hit", slam);
    const bob = mix(
      "bob",
      walk * sin(2 * gait) + run * sin(step) + 0.21 * sin(clock),
    );
    const flight = mix("flight", run * max(0, sin(step + 0.43)) * 5);
    const jump = action === SPIN ? gate(0.33, 0.46, 0.47, 0.58, p) * 6 : 0;
    const hop = flight + jump + (action === PAW_BOTH ? 4.8 * pull : 0);
    const hip =
      23 + hop + 1.7 * bob - sit * 11 - rest * 11 + reach * 3 - tuck * 4;
    const chest =
      24 +
      hop -
      0.7 * bob +
      sin(clock) * 0.53 +
      sit * 3 -
      rest * 12 -
      reach * 12 +
      pull * 4 -
      hit * 8 -
      tuck * 5;
    const hipZ =
      -12 + sit * 4 + running * sin(step) * 3 - reach * 1.7 + tuck * 4;
    const chestZ =
      12 - sit * 8 - running * sin(step) * 2 + reach * 4 + hit * 3 - tuck * 4;
    const height = chest + 13 - rest * 5 - reach * 7 + call * 2 - tuck * 6;
    const z = chestZ + 5 + 2 * rest + 3 * reach + hit * 1.8 - tuck * 2;
    link(torso, hip, hipZ, chest, chestZ, 12.35 + rest, 10.5);
    link(neck, chest, chestZ, height, z, 10.32, 8.75);
    tail(hip, hipZ, clock, max(sit, rest, tuck), running, bend);
    for (let i = 0; i < 4; i++) {
      const front = i >= 2;
      const strikes =
        front &&
        (action === PAW_BOTH || action === (i === 3 ? PAW_LEFT : PAW_RIGHT));
      legs[i](
        front ? chest : hip,
        front ? chestZ : hipZ,
        gait,
        walk,
        run,
        sit,
        rest,
        reach,
        strikes ? wind : 0,
        strikes ? slam : 0,
        tuck,
        hop,
        strikes ? p : 0,
        action === SPIN && rest > 0.01,
      );
    }
    const nod = mix(
      "nod",
      action === IDLE ? 0.19 * sin(clock) : 0.05 * cos(clock),
    );
    const pitch =
      -0.13 * pull + 0.41 * hit + 0.17 * reach + 0.78 * tuck - 0.08 * running;
    const tilt =
      (action === PAW_LEFT ? 1 : action === PAW_RIGHT ? -1 : 0) * 0.19 * pull;
    head(
      height,
      z,
      clock,
      bob,
      rest,
      happy,
      call,
      nod + turn,
      pitch,
      tilt,
      tuck,
      live || action === IDLE || action === SIT,
    );
  };
}
function symbols(scene, shape) {
  const dots = group(scene, 30, 59, 0);
  for (let i = 0; i < 8; i++) {
    const a = (i * TAU) / 8,
      r = 0.8 + i * 0.23;
    shape.oval(dots, ink, 7 * cos(a), 7 * sin(a), 0, r, r, r);
  }
  const heart = group(scene, 0, 68, 0);
  for (let s of [-1, 1])
    shape.oval(heart, 0xff456c, 2.25 * s, 0, 0, 3.25, 5.5, 2.9).rotation.z =
      -s * 0.6;
  const sleep = group(scene, 22, 49, 0);
  for (let i = 0; i < 2; i++) {
    const z = group(sleep, i * 9, i * 10, 0);
    for (let s of [-1, 1]) shape.oval(z, ink, 0, 3 * s, 0, 4, 0.84, 0.84);
    shape.oval(z, ink, 0, 0, 0, 4.6, 0.8, 0.8).rotation.z = 0.75;
  }
  const stars = group(scene, 0, 42, 0);
  for (let index = 0; index < 3; index++) {
    const angle = (index * TAU) / 3;
    const star = group(stars, 20 * cos(angle), 0, 20 * sin(angle));
    for (let k = 0; k < 3; k++)
      shape.oval(star, 0xffbb18, 0, 0, 0, 3.4, 0.99, 0.87).rotation.z =
        (k * PI) / 3;
  }
  return (action, step, pulse) => {
    const dizzy =
      action === SPIN ? gate(0.47, 0.56, 0.78, 0.96, step / TAU) : 0;
    stars.visible = dizzy > 0.01;
    stars.scale.setScalar(dizzy);
    stars.rotation.y = step * 3;
    for (const star of stars.children) star.rotation.y = -stars.rotation.y;
    dots.visible = action === LOADING;
    dots.rotation.z = -step;
    sleep.visible = action === SLEEP;
    sleep.position.y = 48 + 3 * sin(step);
    heart.visible = action === PURR;
    heart.scale.setScalar(0.1 + 0.96 * pulse);
    heart.position.x = 7 * sin(step);
  };
}

export function createModel(canvas) {
  const renderer = new THREE.WebGLRenderer({
    canvas,
    alpha: true,
    antialias: true,
  });
  const scene = new THREE.Scene();
  const camera = new THREE.OrthographicCamera(-51, 51, 51, -51, 1, 320);
  camera.position.set(0, 79, 150);
  camera.lookAt(0, 30, 0);
  const light = new THREE.DirectionalLight(0xfff7ec, 2.38);
  light.position.set(-4, 7, 5);
  const rim = new THREE.DirectionalLight(0xfff7fc, 3.2);
  rim.position.set(3, 4, -5);
  scene.add(light, rim, new THREE.HemisphereLight(0xf9f8ff, 0xe8c7b8, 1.32));
  const shape = shapes(),
    shadow = contact(scene),
    fx = symbols(scene, shape);
  const pivot = group(scene),
    axis = group(pivot),
    roll = group(axis, 0, 18, 0);
  const { begin, mix } = createBlend();
  const pets = [];
  let active,
    heading = 0,
    previousTime = 0,
    previousPet = -1;
  function draw(
    pet,
    action,
    phase,
    time,
    facing,
    look,
    live = false,
    rollSign = 1,
  ) {
    begin(pet, action, time, live);
    if (!pets[pet]) {
      const body = group(roll, 0, -18, 0);
      pets[pet] = { body, pose: kitten(body, shape, pet === 1, shadow, mix) };
    }
    if (active !== pets[pet]) {
      if (active) active.body.visible = false;
      active = pets[pet];
      active.body.visible = true;
    }
    const step = TAU * phase,
      pulse = sin(PI * phase);
    const tumble = action === ROLL ? gate(0, 0.23, 0.78, 1, phase) : 0;
    const spin = action === SPIN;
    const fallen = spin ? gate(0.44, 0.58, 0.75, 0.96, phase) : 0;
    const rest =
      action === SLEEP
        ? 1
        : action === LIE_DOWN
          ? ease(phase)
          : action === WAKE
            ? 1 - ease(phase)
            : fallen * 0.7;
    const yaw = Math.atan2(facing, look);
    const dt = time - previousTime;
    const delta = yaw - heading;
    const difference = Math.atan2(sin(delta), cos(delta));
    if (live && previousPet === pet && dt >= 0 && dt < 0.4)
      heading += difference * (1 - Math.exp(-dt * 25));
    else heading = yaw;
    previousTime = time;
    previousPet = live ? pet : -1;
    const lead = live
      ? max(
          -0.46,
          min(
            0.46,
            yaw - heading === 0
              ? 0
              : Math.atan2(sin(yaw - heading), cos(yaw - heading)),
          ),
        )
      : 0;
    const turns = spin
      ? 2 * TAU * ramp(0, 0.52, phase)
      : action === PURR
        ? TAU * ease(phase)
        : 0;
    axis.rotation.y = heading + turns;
    // Tuck the paws and curve the spine as the kitten rolls over one
    // shoulder. The floor shadow stays behind while the torso turns.
    roll.rotation.z = fallen * 1.44 - 0.27 * tumble * sin(step) * rollSign;
    roll.position.y = 18 - 3 * fallen;
    pivot.rotation.z =
      action === ROLL ? -rollSign * TAU * ramp(0.09, 0.91, phase) : 0;
    pivot.rotation.y = 0.31 * tumble * sin(step);
    axis.position.y = -18 * tumble;
    pivot.position.y = 18 * tumble + 1.2 * tumble * tumble;
    shadow.rotation.z = heading + turns;
    shadow.scale.set(25, 38 - tumble * 9, 1);
    shadow.material.opacity = 1 - 0.26 * tumble;
    const curl = mix("curl", tumble);
    active.pose(
      action,
      step,
      pulse,
      mix("rest", rest),
      live ? time * 1.95 : step,
      live,
      curl,
      lead + 0.3 * fallen * sin(step * 6),
      lead,
    );
    fx(action, step, pulse);
    renderer.render(scene, camera);
  }
  function setDetail(close) {
    const resolution = close ? 448 : 224;
    if (canvas.width !== resolution)
      renderer.setSize(resolution, resolution, false);
  }
  function dispose() {
    shadow.geometry.dispose();
    shadow.material.map.dispose();
    scene.traverse((node) => {
      if (node !== shadow && node.material?.isMeshBasicMaterial)
        node.material.dispose();
    });
    shadow.material.dispose();
    shape.dispose();
    // A later player can reuse the canvas without inheriting texture upload flags.
    renderer.resetState();
    renderer.dispose();
  }
  return { draw, dispose, setDetail };
}

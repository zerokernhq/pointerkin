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
const milk = 0xfff5da,
  ink = 0x372035,
  rose = 0xff8a87;
const coats = [
  [0xff9c37, 0xce5923],
  [0x383647, 0x222336],
  [0xffedcd, 0x444153],
  [0xffc366, 0xa95028],
];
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
  const sphere = own(new THREE.SphereGeometry(1, 28, 20));
  const small = own(new THREE.SphereGeometry(1, 14, 10));
  const ear = own(new THREE.SphereGeometry(1, 24, 18));
  const verts = ear.attributes.position;
  for (let i = 0; i < verts.count; i++) {
    const y = verts.getY(i),
      width = 1 - 0.69 * y;
    verts.setXYZ(i, verts.getX(i) * width, y, verts.getZ(i) * width);
  }
  ear.computeVertexNormals();
  function material(color) {
    if (!mats.has(color)) {
      const material = new THREE.MeshPhongMaterial({
        color,
        specular: 0x151117,
        shininess: 15,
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
  blur.addColorStop(0.5, "#24203c42");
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

function eyes(parent, shape, x, y, z, angle, iris, scale = 1) {
  const sockets = [];
  const closedLids = [];
  const lid = shape.own(new THREE.TorusGeometry(3.9, 0.64, 6, 12, 1.9));
  for (const side of [-1, 1]) {
    const g = group(parent, x * side, y, z);
    g.rotation.y = side * angle;
    g.scale.setScalar(scale);
    shape.oval(g, iris, 0, 0, 0, 4.3, 5.25, 1.68);
    shape.oval(g, 0x291d31, 0, 0, 0.8, 3.55, 4.72, 1.65);
    shape.oval(g, 0xffffff, -1.2, 1.8, 2.28, 1.09, 1.16, 0.49);
    shape.oval(g, 0xffdbb6, 1.53, -1.8, 2.09, 0.5, 0.5, 0.3);
    sockets.push(g);
    const line = shape.oval(
      parent,
      iris === 0xffcc41 ? iris : ink,
      x * side,
      y + 2.2,
      z + 0.98,
      scale,
      scale,
      scale,
      lid,
    );
    line.rotation.set(0, side * angle, -PI / 2 - 0.95, "YXZ");
    closedLids.push(line);
  }
  return (closed) => {
    for (const eye of sockets) {
      eye.visible = closed < 0.86;
      eye.scale.y = scale * (1 - closed * 0.9);
    }
    for (const lid of closedLids) lid.visible = closed >= 0.86;
  };
}

// Refit a fixed tube to an animated tail centerline. The final rings close
// like a hemisphere and carry the brush tip color around the bend.
function makeTail(body, shape, fur, tip, dog) {
  const rings = 26,
    sides = 12;
  const g = shape.own(new THREE.BufferGeometry());
  const points = new THREE.BufferAttribute(
    new Float32Array((rings + 1) * sides * 3),
    3,
  );
  points.setUsage(THREE.DynamicDrawUsage);
  const colors = [],
    indices = [];
  const color = new THREE.Color();
  for (let i = 0; i <= rings; i++) {
    color.set(i >= 20 ? tip : fur);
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
  const mat = shape.material(0xfefefe);
  mat.vertexColors = true;
  const mesh = new THREE.Mesh(g, mat);
  mesh.frustumCulled = false;
  body.add(mesh);
  const path = Array.from({ length: rings + 1 }, () => new THREE.Vector3());
  const tangent = new THREE.Vector3(),
    u = new THREE.Vector3(),
    v = new THREE.Vector3();
  return (hipY, hipZ, phase, rest, run) => {
    const wag = sin(phase) * (dog ? 13 : 6);
    for (let i = 0; i <= rings; i++) {
      const t = i / rings;
      const side = (wag + 4 * sin(phase - 3 * t)) * t * t;
      const rise = dog ? 20 * t : 26 * t + 2 * sin(phase + 3 * t) * t;
      const sweep = dog ? 19 * sin(t * 2.38) : 18 * sin(t * 2.15);
      path[i].set(
        side + rest * 19 * t,
        hipY + 2 + (1 - rest) * rise - rest * 5 * t - run * (dog ? 7 : 20) * t,
        hipZ - 5 - sweep + rest * 22 * t * t - run * (dog ? 0 : 12) * t * t,
      );
    }
    for (let i = 0; i <= rings; i++) {
      tangent
        .subVectors(path[min(i + 1, rings)], path[max(0, i - 1)])
        .normalize();
      u.set(1, 0, 0);
      v.crossVectors(tangent, u).normalize();
      u.crossVectors(v, tangent);
      const t = i / rings;
      const radius =
        (dog ? 5.8 + sin(t * PI) * 1.5 : 4.6 - 1.1 * t) *
        Math.sqrt(1 - max(0, (i - rings + 4) / 4) ** 2);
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

function makeHead(body, shape, pet) {
  const { oval } = shape;
  const dog = pet === 3,
    dark = pet === 1,
    calico = pet === 2;
  const [fur, mark] = coats[pet];
  const head = group(body),
    ears = [];
  oval(head, fur, 0, 0, 0, 20.5, 17.8, 17.5);
  if (pet === 0) {
    for (let i = -1; i <= 1; i++) {
      const stripe = oval(
        head,
        mark,
        5 * i,
        12,
        11.3 - i * i * 0.6,
        1.6,
        5.2,
        1.46,
      );
      stripe.rotation.x = -0.79;
      stripe.rotation.z = i * 0.13;
    }
  }
  if (calico) {
    oval(head, mark, -10.2, 4, 8.1, 9.1, 10.4, 7.75);
    oval(head, 0xf89236, 9.35, 8, 5, 9.85, 8.8, 8.05);
  }
  for (const s of [-1, 1]) {
    const ear = group(head, s * (dog ? 17 : 12), dog ? 9 : 12, dog ? 1 : -1);
    if (dog) {
      oval(ear, mark, 3 * s, -9, 1, 7.8, 13.6, 8.7).rotation.z = s * 0.16;
    } else {
      oval(
        ear,
        calico ? (s > 0 ? 0xff953f : mark) : fur,
        0,
        3,
        0,
        7.5,
        12.6,
        5.6,
        shape.ear,
      );
      oval(
        ear,
        dark ? 0xab6c83 : 0xff8975,
        0,
        4,
        2.35,
        4.75,
        8.9,
        3.5,
        shape.ear,
      );
    }
    ears.push(ear);
    oval(
      head,
      dark ? 0xc47488 : 0xff8975,
      s * 12,
      -5,
      12.8,
      2.75,
      1.24,
      1,
    ).rotation.y = s * 0.62;
  }
  const blink = eyes(
    head,
    shape,
    8.55,
    0.32,
    15.72,
    0.44,
    dark ? 0xffcc41 : milk,
  );
  const muzzle = dark ? 0x575161 : milk;
  const mouth = group(head, 0, -7.2, 16.5);
  oval(mouth, ink, 0, 0, 0, 3.2, 3.95, 1.6);
  oval(mouth, rose, 0, -1.9, 0.81, 2.1, 2.4, 1.13);
  for (const s of [-1, 1])
    oval(head, muzzle, s * 2.35, -4, 16.64, 3.65, 3.15, 3.02);
  oval(
    head,
    dark ? 0xff9390 : ink,
    0,
    -2.73,
    19.5,
    dog ? 3.2 : 1.94,
    dog ? 2.5 : 1.35,
    dog ? 2 : 1.17,
  );
  return (height, z, beat, bob, rest, happy, call, nod, run, canBlink) => {
    head.position.set(0, height, z);
    head.rotation.set(
      -0.19 + 0.04 * bob - 0.28 * call + 0.21 * rest - 0.095 * run,
      nod,
      0.05 * sin(beat) + happy * 0.25,
    );
    for (let i = 0; i < ears.length; i++) {
      const sign = i === 0 ? -1 : 1;
      ears[i].rotation.z =
        sign *
        (dog
          ? 0.14 + 0.3 * run + 0.15 * bob
          : -0.29 - 0.09 * sin(beat + i) - 0.45 * rest);
      ears[i].rotation.x = dog ? 0.08 + 0.23 * bob : 0.08 * sin(beat * 2 + i);
    }
    blink(
      max(rest, happy, canBlink ? ease((sin(beat - 1.4) - 0.969) * 34) : 0),
    );
    mouth.visible = dog || call > 0.015;
    mouth.scale.y = dog ? 0.49 + 0.48 * call : 0.95 * call;
  };
}

function link(oval, y1, z1, y2, z2, radius, extra) {
  const dy = y2 - y1,
    dz = z2 - z1;
  oval.position.y = (y1 + y2) * 0.5;
  oval.position.z = (z1 + z2) * 0.5;
  oval.rotation.x = Math.atan2(dz, dy);
  oval.scale.set(radius, Math.hypot(dy, dz) * 0.5 + extra, radius);
}

function makeLeg(body, shape, pet, side, front, shadow, mix) {
  const index = (front ? 2 : 0) + Number(side > 0);
  const xKey = "stride" + index,
    yKey = "lift" + index,
    pawKey = "paw" + index;
  const { oval } = shape;
  const fur = coats[pet][0];
  const leg = group(body, side * 8.25);
  const footprint = shadow.clone();
  footprint.material = shadow.material.clone();
  footprint.scale.set(9, 10, 1);
  leg.add(footprint);
  const thigh = oval(leg, fur, 0, 0, 0, 7, 8, 7);
  const shin = oval(leg, fur, 0, 0, 0, 5, 7, 5);
  const paw = group(leg);
  const pads = group(paw);
  oval(paw, pet === 1 ? 0x302d40 : milk, 0, 0, 0, 5.5, 4.5, 6.35);
  oval(pads, rose, 0, -4, 0, 2.1, 0.7, 2.12);
  for (let i = -1; i <= 1; i++)
    oval(pads, rose, i * 2.2, -3.65, 3 - i * i * 0.49, 0.8, 0.62, 0.88);
  return (height, z, step, walk, run, sit, rest, reach, raised, roll) => {
    const offset = side < 0 ? PI : 0;
    const a = step + offset + (front ? 0 : PI * 0.85);
    const gallop = step + (front ? 0 : PI) + side * 0.37;
    const stride = mix(xKey, cos(a) * walk * 8 + sin(gallop) * run * 11);
    const lift = mix(
      yKey,
      max(0, -sin(a)) * walk * 5 + max(0, cos(gallop)) * run * 7,
    );
    raised = mix(pawKey, raised);
    const y = 4.5 + lift + raised * 24;
    const foot =
      z +
      stride +
      1.5 +
      (front ? reach * 14 + rest * 9 + raised * 22 : sit * 7 + rest * 4);
    const kneeZ =
      (z + foot) / 2 + (front ? -1 : 1) * (1.8 + lift * 0.35 + rest * 3);
    const kneeY = (height + y) * 0.5 - 5 * raised;
    link(thigh, height, z, kneeY, kneeZ, front ? 5.88 : 7.42, 5.1);
    link(shin, kneeY, kneeZ, y, foot, 5.15, 4);
    paw.position.set(0, y, foot);
    pads.visible = raised > 0.32;
    footprint.visible = raised < 0.2 && !roll;
    footprint.position.set(0, 0.03, foot);
    footprint.material.opacity = 0.88 * max(0, 1 - (lift + raised * 24) / 6);
    paw.rotation.x = -1.89 * raised - 0.08 * lift;
  };
}

function mammal(body, shape, pet, shadow, mix) {
  const [fur, mark] = coats[pet];
  const torso = shape.oval(body, fur, 0, 0, 0, 14, 21, 14);
  const neck = shape.oval(body, fur, 0, 0, 0, 11, 12, 11);
  if (pet === 2) {
    shape.oval(torso, mark, -0.57, -0.42, -0.52, 0.45, 0.33, 0.44);
    shape.oval(torso, 0xf98c2d, 0.37, -0.31, -0.63, 0.62, 0.4, 0.4);
  }
  const legs = Array.from({ length: 4 }, (_, i) =>
    makeLeg(body, shape, pet, i % 2 ? 1 : -1, i >= 2, shadow, mix),
  );
  const head = makeHead(body, shape, pet);
  const tail = makeTail(
    body,
    shape,
    pet === 2 ? 0xf49a50 : fur,
    pet === 1 ? mark : milk,
    pet === 3,
  );
  return (action, step, pulse, rest, clock, live) => {
    const walk = Number(action === WALK),
      run = Number(action === RUN);
    const running = mix("running", run);
    const sit = mix("sit", Number(action === SIT || action === LOADING));
    const reach = mix("reach", action === STRETCH ? pulse : 0);
    const happy = mix("happy", action === PURR ? pulse : 0),
      call = mix("call", action === MEOW ? pulse : 0);
    const bob = mix(
      "bob",
      walk * sin(2 * step) + run * sin(step) + 0.2 * sin(clock),
    );
    const hop = bob * 1.35 + mix("hop", run * (2 + 2 * sin(step)));
    const p = step / TAU;
    const tap = action >= PAW_LEFT && action <= PAW_BOTH;
    const windup = tap ? ease(p / 0.23) * (1 - ease((p - 0.24) / 0.17)) : 0;
    const impact = tap
      ? ease((p - 0.29) / 0.14) * (1 - ease((p - 0.45) / 0.34))
      : 0;
    const shift = mix("shift", windup * 3 - impact * 7);
    const hip = 19 + hop - sit * 7 - rest * 7 + reach * 3;
    const chest =
      20 + shift + hop + sin(clock) * 0.56 + sit * 3 - rest * 8 - reach * 8;
    const hipZ = -10 + sit * 5,
      chestZ = 10 - sit * 5;
    const height = chest + 14 - rest * 5 - reach * 4 + 2 * call;
    const z = chestZ + 4 + 3 * rest + 2 * reach;
    link(torso, hip, hipZ, chest, chestZ, 14, 10);
    link(neck, chest, chestZ, height, z, 11.8, 7);
    tail(hip, hipZ, clock * (pet === 3 ? 3 : 1), rest, running);
    for (let i = 0; i < 4; i++) {
      const front = i >= 2;
      const strikes =
        front &&
        (action === PAW_BOTH || action === (i === 3 ? PAW_LEFT : PAW_RIGHT));
      legs[i](
        front ? chest : hip,
        front ? chestZ : hipZ,
        step,
        walk,
        run,
        sit,
        rest,
        reach + (strikes ? impact : 0),
        strikes ? windup : 0,
        action === ROLL,
      );
    }
    const nod = mix(
      "nod",
      action === IDLE ? 0.2 * sin(clock) : 0.056 * cos(clock),
    );
    head(
      height,
      z,
      clock,
      bob,
      rest,
      happy,
      call,
      nod,
      running,
      live || action === IDLE || action === SIT,
    );
  };
}

function dragonfly(body, shape, mix) {
  const { oval } = shape;
  const teal = 0x14bba8;
  const thorax = group(body);
  oval(thorax, 0x088b92, 0, 0, 0, 8.1, 9.25, 10.5);
  const head = group(thorax, 0, 6, 11.25);
  oval(head, 0x35dfbd, 0, 0, 0, 14, 12, 12);
  const wings = [];
  for (const side of [-1, 1]) {
    oval(head, 0xc6fff3, 8 * side, 3, 6.5, 7.3, 7.8, 7.4);
    oval(head, rose, 8 * side, -4.6, 9.2, 2, 0.9, 1);
    for (let row = 0; row < 2; row++) {
      const wing = group(thorax, side * 4, 4, -row * 5);
      const length = row ? 16 : 19;
      const panel = oval(wing, 0x70d1ed, side * length, 0, 0, length, 2, 6);
      panel.material.transparent = true;
      panel.material.opacity = 0.73;
      panel.material.depthWrite = false;
      oval(wing, 0xc8fcff, side * length, 0.65, 0, length * 0.89, 1.62, 4.95);
      oval(wing, 0xffffff, side * (length + 6), 2.12, 1.25, 4, 0.36, 1.1);
      wings.push(wing);
    }
  }
  const blink = eyes(head, shape, 8, 3, 13.34, 0.12, 0x144459, 0.9);
  const mouth = oval(head, 0x143e47, 0, -4.5, 11.3, 2.7, 1.66, 1);
  const beads = Array.from({ length: 8 }, (_, i) => {
    const r = 4.3 - i * 0.24;
    return oval(thorax, i % 2 ? teal : 0x097b86, 0, 0, 0, r, r, r * 1.16);
  });
  return (action, step, pulse, rest, clock, live) => {
    const run = action === RUN;
    const dive = mix("dive", action === STRETCH ? pulse : 0);
    const wingBeat = live
      ? clock * 11
      : step * (action === IDLE ? 11 : run ? 3 : 4);
    const flap = sin(wingBeat) * (1 - rest);
    thorax.position.y =
      32 +
      sin(clock) * 3 -
      17 * rest -
      7 * dive -
      mix("land", action === SIT ? 10 : 0);
    thorax.rotation.x =
      -0.47 +
      0.08 * sin(clock) +
      dive * 0.44 +
      rest * 0.44 +
      mix("rush", run ? 0.28 : 0);
    head.rotation.x = 0.28 - 0.07 * sin(clock);
    blink(
      max(rest, action === PURR ? pulse : 0, ease((sin(clock) - 0.97) * 36)),
    );
    mouth.scale.y = 1.25 + (action === MEOW ? 3.4 * pulse : 0);
    for (let i = 0; i < wings.length; i++) {
      const side = i < 2 ? -1 : 1,
        row = i % 2;
      const reach =
        action === PAW_BOTH || action === PAW_LEFT + Number(side > 0)
          ? pulse
          : 0;
      wings[i].rotation.set(
        0,
        side * (row ? 0.56 : -0.16),
        side * (0.5 + 0.33 * flap + 0.57 * reach - row * 0.54 - 0.18 * rest),
        "YXZ",
      );
    }
    for (let i = 0; i < beads.length; i++) {
      beads[i].position.set(
        i * 0.61 * sin(clock - i * 0.37),
        -0.85 * i + 1.5 * sin(clock - i * 0.46),
        -9 - 4 * i,
      );
    }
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
  return (action, step, pulse) => {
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
  const camera = new THREE.OrthographicCamera(-48, 48, 48, -48, 1, 320);
  camera.position.set(0, 83, 150);
  camera.lookAt(0, 31, 0);
  const light = new THREE.DirectionalLight(0xfff6ea, 2.06);
  light.position.set(-4, 7, 5);
  const rim = new THREE.DirectionalLight(0xfff6dc, 2.28);
  rim.position.set(3, 4, -5);
  scene.add(light, rim, new THREE.HemisphereLight(0xfffaff, 0xffdddb, 1.78));
  const shape = shapes(),
    shadow = contact(scene),
    fx = symbols(scene, shape);
  const pivot = group(scene, 0, 30, 0);
  const { begin, mix } = createBlend();
  const pets = [];
  let active;
  function draw(pet, action, phase, time, facing, look, live = false) {
    begin(pet, action, time, live);
    if (!pets[pet]) {
      const body = group(pivot, 0, -30, 0);
      pets[pet] = {
        body,
        pose:
          pet === 4
            ? dragonfly(body, shape, mix)
            : mammal(body, shape, pet, shadow, mix),
      };
    }
    if (active !== pets[pet]) {
      if (active) active.body.visible = false;
      active = pets[pet];
      active.body.visible = true;
    }
    const step = phase * TAU,
      pulse = sin(phase * PI);
    const rest =
      action === SLEEP
        ? 1
        : action === LIE_DOWN
          ? ease(phase)
          : action === WAKE
            ? 1 - ease(phase)
            : action === SPIN
              ? ease((phase - 0.55) * 5) * ease((1 - phase) * 6)
              : 0;
    const turning = action === SPIN ? 2 : action === PURR ? 1 : 0;
    const angle = Math.atan2(facing, look) + turning * TAU * ease(phase);
    active.body.rotation.y = angle;
    const tumble = action === ROLL ? pulse : 0;
    pivot.rotation.z =
      action === ROLL ? -step : action === SPIN ? 0.18 * sin(step * 2) : 0;
    pivot.position.y = 30 + 6 * tumble;
    pivot.scale.setScalar(1 - 0.18 * tumble);
    shadow.rotation.z = angle;
    shadow.scale.set(pet === 4 ? 20 : 26, pet === 4 ? 21 : 36, 1);
    shadow.material.opacity = (pet === 4 ? 0.42 : 1) - 0.33 * tumble;
    // A continuous secondary clock keeps ear, blink and tail phases intact
    // across live gait changes. Inspection always samples the specified pose.
    active.pose(
      action,
      step,
      pulse,
      mix("rest", rest),
      live ? time * 1.95 : step,
      live,
    );
    fx(action, step, pulse);
    renderer.render(scene, camera);
  }
  function dispose() {
    shadow.geometry.dispose();
    shadow.material.map.dispose();
    scene.traverse((node) => {
      if (node !== shadow && node.material?.map === shadow.material.map)
        node.material.dispose();
    });
    shadow.material.dispose();
    shape.dispose();
    // A later player can reuse the canvas without inheriting texture upload flags.
    renderer.resetState();
    renderer.dispose();
  }
  return { draw, dispose };
}

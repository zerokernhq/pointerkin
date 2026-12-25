"use strict";

const byId = (id) => document.getElementById(id);
const pets = ["Ginger", "Midnight", "Calico", "Dog", "Dragonfly"];
const actions = [
  "Idle",
  "Walk",
  "Run",
  "Sit",
  "Loading",
  "Lie down",
  "Sleep",
  "Wake up",
  "Left paw",
  "Right paw",
  "Both paws",
  "Spin",
  "Purr",
  "Stretch",
  "Meow",
  "Roll",
];
const reduced = matchMedia("(prefers-reduced-motion: reduce)");
const stage = byId("stage");
const actor = byId("actor");
const modelCanvas = byId("model");
const dimension = byId("dimension");
let model;
const frame = byId("frame");
let pet = 0,
  clip = 0,
  phase = 0;
let previewing = false,
  paused = reduced.matches,
  followingPaused = false;
let sceneryPaused = reduced.matches,
  engine;
let heroVisible = false,
  stageVisible = false,
  frameRequest;
let x,
  y,
  held = 0,
  impulse = 0,
  aim = 0,
  head = 0;

function paint(canvas, ptr) {
  const size = canvas.width;
  const pixels = new Uint8ClampedArray(
    engine.memory.buffer,
    ptr,
    size * size * 4,
  );
  canvas.getContext("2d").putImageData(new ImageData(pixels, size, size), 0, 0);
}

function preview(canvas, animal, action, time, facing, look) {
  paint(
    canvas,
    engine.kin_preview(canvas.width, animal, action, time, facing, look),
  );
}

function scene(time, dt = 0) {
  const idle = time / engine.kin_duration(0);
  head += (aim - head) * (1 - Math.exp(-16 * dt));
  preview(byId("cat"), 1, 0, (idle + 0.29) % 1, 0.59 + head * 0.22, 0.74);
  preview(byId("pup"), 3, 0, (idle + 0.67) % 1, -0.59 + head * 0.22, 0.74);
  const fly = byId("fly");
  preview(fly, 4, 0, (idle + 0.2) % 1, -1, 0.14);
  fly.style.translate =
    Math.sin(time * 1.8) * 8 + "px " + Math.cos(time * 2) * 7 + "px";
}

function updatePlayButton(id, stopped, label) {
  schedule();
  const button = byId(id);
  button.setAttribute("aria-label", (stopped ? "Play " : "Pause ") + label);
  button
    .querySelector("use")
    .setAttribute("href", stopped ? "#play" : "#pause");
}

function choices(container, labels, pick) {
  labels.forEach((label, index) => {
    const button = document.createElement("button");
    button.textContent = label;
    button.onclick = () => pick(index);
    container.append(button);
  });
}

function select(container, index) {
  Array.from(container.children).forEach((button, i) =>
    button.setAttribute("aria-pressed", i === index),
  );
}

function choosePet(index) {
  pet = index;
  select(byId("pets"), pet);
  actor.setAttribute("aria-label", pets[pet] + (pet < 3 ? " cat" : ""));
  modelCanvas.setAttribute("aria-label", actor.getAttribute("aria-label"));
  engine.kin_pet(pet);
  byId("list").children[14].textContent = [
    "Meow",
    "Meow",
    "Meow",
    "Bark",
    "Buzz",
  ][pet];
  byId("quick").children[1].textContent = byId("list").children[14].textContent;
  redraw();
  drawSamples();
}

function chooseClip(index) {
  clip = index;
  phase = 0;
  select(byId("list"), clip);
  frame.max = Math.round(engine.kin_duration(clip) * 30);
  redraw();
  drawSamples();
}

function mode(preview) {
  previewing = preview;
  byId("clips").setAttribute("aria-pressed", preview);
  byId("follow").setAttribute("aria-pressed", !preview);
  byId("export").hidden =
    byId("strip").hidden =
    byId("player").hidden =
    byId("list").hidden =
      !preview;
  byId("quick").hidden =
    byId("reaction").hidden =
    byId("hold").hidden =
      preview;
  stage.style.touchAction = preview ? "auto" : "none";
  held = impulse = 0;
  actor.width = actor.height = preview ? 320 : 192;
  byId("instructions").textContent = preview
    ? "Pick a motion, then play or step through the frames."
    : "Pick a friend, then move, click or drag inside the field.";
  schedule();
  redraw();
  drawSamples();
}

function loadModel() {
  return new Promise((resolve, reject) => {
    const script = document.createElement("script");
    script.src = window.pointerkinModelURL || "./model.bundle.js";
    script.onload = resolve;
    script.onerror = reject;
    document.head.append(script);
  });
}

async function toggleDimension() {
  if (dimension.disabled) return;
  dimension.disabled = true;
  byId("model-error").hidden = true;
  if (model) {
    model.dispose();
    model = undefined;
  } else {
    dimension.textContent = "Loading…";
    try {
      if (!window.Pointerkin3D) await loadModel();
      model = window.Pointerkin3D.createModel(modelCanvas);
    } catch {
      byId("model-error").hidden = false;
    }
  }
  dimension.disabled = false;
  dimension.textContent = model ? "Back to 2D" : "Try 3D";
  dimension.setAttribute("aria-pressed", Boolean(model));
  actor.hidden = Boolean(model);
  modelCanvas.hidden = !model;
  drawSamples();
  redraw();
}

function sample(canvas, animal, action, progress, angle, renderer) {
  const facing = Math.sin(angle),
    look = -Math.cos(angle);
  if (!renderer) {
    preview(canvas, animal, action, progress, facing, look);
    return;
  }
  renderer.draw(
    animal,
    action,
    progress,
    progress * engine.kin_duration(action),
    facing,
    look,
  );
  if (canvas === modelCanvas) return;
  const ctx = canvas.getContext("2d");
  ctx.clearRect(0, 0, canvas.width, canvas.height);
  ctx.drawImage(modelCanvas, 0, 0, canvas.width, canvas.height);
}

async function exportSheet() {
  const side = 128;
  const count = Number(frame.max);
  const angle = (byId("direction").selectedIndex * Math.PI) / 4;
  const sheet = document.createElement("canvas");
  sheet.width = side * 8;
  sheet.height = side * Math.ceil(count / 8);
  const context = sheet.getContext("2d");
  const tile = document.createElement("canvas");
  tile.width = tile.height = side;
  const name = [
    pets[pet] + (model ? "-3d" : ""),
    byId("list").children[clip].textContent,
    byId("direction").value,
    count,
  ]
    .join("-")
    .toLowerCase()
    .replaceAll(" ", "-");
  const animal = pet,
    action = clip,
    renderer = model;
  const save = byId("export");
  save.disabled = true;
  try {
    for (let i = 0; i < count; i++) {
      sample(tile, animal, action, i / count, angle, renderer);
      context.drawImage(tile, (i % 8) * side, Math.floor(i / 8) * side);
      if (renderer && i % 4 === 3) {
        redraw();
        await new Promise(requestAnimationFrame);
        if (model !== renderer) return;
      }
    }
  } finally {
    save.disabled = false;
    if (renderer) redraw();
  }
  sheet.toBlob((blob) => {
    if (!blob) return;
    const link = document.createElement("a");
    link.href = URL.createObjectURL(blob);
    link.download = name + ".png";
    link.click();
    setTimeout(() => URL.revokeObjectURL(link.href), 1000);
  });
}

function drawSamples() {
  if (!previewing) return;
  const strip = byId("strip");
  const count = Number(frame.max);
  const angle = (byId("direction").selectedIndex * Math.PI) / 4;
  strip.replaceChildren();
  for (let i = 0; i < 8; ++i) {
    const number = Math.round((i * (count - 1)) / 7) + 1;
    const button = document.createElement("button");
    button.textContent = number;
    button.setAttribute("aria-label", "Frame " + number);
    button.onclick = () => step(number);
    const canvas = document.createElement("canvas");
    canvas.width = canvas.height = 120;
    sample(canvas, pet, clip, (number - 1) / count, angle, model);
    button.prepend(canvas);
    strip.append(button);
  }
  if (model) redraw();
}

function position(size, cx, cy) {
  const left = Math.min(stage.clientWidth - size, Math.max(0, cx - size / 2));
  const top = Math.min(stage.clientHeight - size, Math.max(0, cy - size / 2));
  const target = model ? modelCanvas : actor;
  target.style.width = size + "px";
  target.style.transform = "translate(" + left + "px," + top + "px)";
}

function redraw() {
  const action = previewing ? clip : engine.kin_action();
  const label = byId("list").children[action].textContent;
  if (byId("status").textContent !== label) byId("status").textContent = label;
  if (!previewing) {
    position(petSize(), engine.kin_x(), engine.kin_y());
    if (model)
      model.draw(
        pet,
        action,
        engine.kin_phase(),
        engine.kin_time(),
        engine.kin_facing(),
        engine.kin_look(),
        true,
      );
    else paint(actor, engine.kin_render(actor.width));
    return;
  }
  const angle = (byId("direction").selectedIndex * Math.PI) / 4;
  sample(model ? modelCanvas : actor, pet, clip, phase, angle, model);
  position(
    Math.min(stage.clientHeight * 0.75, 260),
    stage.clientWidth / 2,
    stage.clientHeight / 2,
  );
  const n = 1 + Math.floor(phase * Number(frame.max));
  if (Number(frame.value) !== n) frame.value = n;
  const count = n + " / " + frame.max;
  if (byId("count").value !== count) byId("count").value = count;
}

function step(value) {
  paused = true;
  updatePlayButton("run", paused, "animation");
  const total = Number(frame.max);
  phase = (((value - 1 + total) % total) + 0.0001) / total;
  redraw();
}

function petSize() {
  return Math.round(Math.min(140, stage.clientWidth * 0.28));
}

function center() {
  x = stage.clientWidth / 2 + petSize() * 0.65;
  y = stage.clientHeight / 2 - petSize() * 0.34;
}

function pointer(event) {
  if (previewing || event.target !== stage || followingPaused) return;
  const box = stage.getBoundingClientRect();
  x = event.clientX - box.left;
  y = event.clientY - box.top;
  held = event.buttons & 7;
  if (event.type === "pointerdown") {
    event.preventDefault();
    impulse |= held;
    stage.setPointerCapture(event.pointerId);
  }
}

function followPause(stopped) {
  followingPaused = stopped;
  held = impulse = 0;
  updatePlayButton("hold", stopped, "playground");
}

function events() {
  dimension.onclick = toggleDimension;
  modelCanvas.addEventListener("webglcontextlost", (e) => {
    e.preventDefault();
    if (model) {
      toggleDimension();
      byId("model-error").hidden = false;
    }
  });
  byId("export").onclick = exportSheet;
  byId("motion").onclick = () => {
    sceneryPaused = !sceneryPaused;
    updatePlayButton("motion", sceneryPaused, "scenery");
  };
  byId("hold").onclick = () => followPause(!followingPaused);
  byId("top").onpointermove = (e) => {
    aim = (e.clientX / window.innerWidth) * 2 - 1;
  };
  byId("top").onpointerleave = () => {
    aim = 0;
  };
  stage.onpointerdown = stage.onpointermove = pointer;
  stage.onpointerup =
    stage.onpointercancel =
    stage.onlostpointercapture =
      () => {
        held = 0;
      };
  stage.oncontextmenu = (event) => {
    if (!previewing) event.preventDefault();
  };
  stage.addEventListener(
    "wheel",
    () => {
      if (!previewing && !followingPaused) impulse |= 8;
    },
    { passive: true },
  );
  byId("follow").onclick = () => mode(false);
  byId("clips").onclick = () => mode(true);
  byId("run").onclick = () => {
    paused = !paused;
    updatePlayButton("run", paused, "animation");
  };
  byId("prev").onclick = () => step(Number(frame.value) - 1);
  byId("next-frame").onclick = () => step(Number(frame.value) + 1);
  frame.oninput = () => step(Number(frame.value));
  byId("direction").onchange = () => {
    redraw();
    drawSamples();
  };
  window.addEventListener("keydown", (e) => {
    if (
      e.code !== "Space" ||
      e.target !== document.body ||
      e.repeat ||
      e.ctrlKey ||
      e.altKey ||
      e.metaKey
    )
      return;
    if (!stageVisible && !heroVisible) return;
    e.preventDefault();
    byId(stageVisible ? (previewing ? "run" : "hold") : "motion").click();
  });
  document.addEventListener("visibilitychange", () => {
    held = impulse = last = previous = 0;
    schedule();
  });
  window.addEventListener("resize", () => {
    center();
    redraw();
  });
  window.addEventListener("hashchange", navigate);
  document
    .querySelectorAll('a[href="#animations"],a[href="#playground"]')
    .forEach((a) => {
      a.onclick = (e) => {
        if (e.ctrlKey || e.metaKey || e.shiftKey || e.altKey) return;
        e.preventDefault();
        if (location.hash !== a.hash) history.pushState(null, "", a.hash);
        navigate();
      };
    });
}

function navigate() {
  if (["#animations", "#playground", "#3d"].includes(location.hash)) {
    mode(location.hash === "#animations");
    if (location.hash === "#3d" && !model) toggleDimension();
    const target = previewing ? "pets" : "playground";
    byId(target).scrollIntoView();
    byId(target).focus({ preventScroll: true });
  }
}

function schedule() {
  const playing =
    (heroVisible && !sceneryPaused) ||
    (stageVisible && !(previewing ? paused : followingPaused));
  if (!document.hidden && playing && !frameRequest)
    frameRequest = requestAnimationFrame(tick);
}

function animate() {
  const observer = new IntersectionObserver((entries) => {
    for (const entry of entries) {
      if (entry.target === stage) stageVisible = entry.isIntersecting;
      else heroVisible = entry.isIntersecting;
    }
    schedule();
  });
  observer.observe(byId("top"));
  observer.observe(stage);
}

let last = 0,
  sceneTime = 0,
  previous = 0,
  lastX,
  lastY;
function tick(now) {
  frameRequest = undefined;
  if (document.hidden) return;
  schedule();
  if (heroVisible && !sceneryPaused) {
    const dt = previous ? Math.min((now - previous) / 1000, 0.1) : 0;
    sceneTime += dt;
    scene(sceneTime, dt);
    previous = now;
  } else previous = 0;
  if (!stageVisible || (previewing ? paused : followingPaused)) {
    last = 0;
    return;
  }
  if (
    !previewing &&
    !impulse &&
    x === lastX &&
    y === lastY &&
    engine.kin_delay() > 16 &&
    now - last + 1 < engine.kin_delay()
  )
    return;
  const dt = last ? Math.min((now - last) / 1000, 0.12) : 1 / 60;
  last = now;
  if (previewing) {
    phase =
      (phase + (dt * Number(byId("speed").value)) / engine.kin_duration(clip)) %
      1;
  } else {
    engine.kin_tick(dt, x, y, held | impulse, petSize());
    lastX = x;
    lastY = y;
    impulse = 0;
  }
  redraw();
}

async function start() {
  const data = window.pointerkinWasm
    ? Uint8Array.from(atob(window.pointerkinWasm), (char) => char.charCodeAt(0))
    : await (await fetch("./kin.wasm")).arrayBuffer();
  const { instance } = await WebAssembly.instantiate(data);
  engine = instance.exports;
  center();
  engine.kin_tick(0.01, x, y, 0, petSize());
  choices(byId("pets"), pets, choosePet);
  Array.from(byId("pets").children).forEach((button, index) => {
    const canvas = document.createElement("canvas");
    canvas.width = canvas.height = 82;
    preview(canvas, index, 0, 0.29, 0.48, 0.8);
    button.prepend(canvas);
  });
  choices(byId("list"), actions, chooseClip);
  const reactions = [10, 14, 12, 13, 11, 15, 4];
  choices(
    byId("quick"),
    reactions.map((i) => actions[i]),
    (index) => {
      followPause(false);
      engine.kin_play(reactions[index]);
    },
  );
  actor.width = actor.height = 192;
  choosePet(1);
  chooseClip(0);
  scene(0);
  updatePlayButton("motion", sceneryPaused, "scenery");
  updatePlayButton("run", paused, "animation");
  events();
  navigate();
  animate();
}

start().catch((error) => {
  byId("error").hidden = false;
  console.error(error);
});

"use strict";

const byId = (id) => document.getElementById(id);
const stage = byId("stage"),
  cat = byId("cat"),
  yarn = byId("yarn");
const modelCanvas = byId("model"),
  fallback = byId("actor");
const modal = byId("download");
const tricks = [...byId("quick").children];
const reduced = matchMedia("(prefers-reduced-motion: reduce)");
const prompt = matchMedia("(pointer: coarse)").matches
  ? "Tap the grass or drag the yarn"
  : "Move your pointer to play";
const hints = [
  "",
  "Walk",
  "Run",
  "Sit",
  "Loading",
  "Getting comfy",
  "Sleeping",
  "Waking up",
  "Left paw",
  "Right paw",
  "Both paws",
  "Spin",
  "Purr",
  "Stretch",
  "Meow",
  "Roll",
];
const WHEEL = 8,
  REVERSE = 16,
  YARN = 32;

let engine, model, audio, source, frame;
let pet = 1,
  paused = reduced.matches,
  muted = false;
let width, height, ceiling, bottom, size, x, y, pointerId;
let portraitSize,
  presenting = true;
let held = 0,
  impulse = 0,
  last = 0,
  dirty = true,
  shown = -1;
let ballRadius,
  ballX,
  ballY,
  rotation = 0,
  reach = 0;
const clamp = (x, low, high) => Math.min(high, Math.max(low, x));
const active = () => !paused && !document.hidden && !modal.open;

function icon(id, label, symbol) {
  const button = byId(id);
  button.title = label;
  button.setAttribute("aria-label", label);
  button.querySelector("use").setAttribute("href", "#" + symbol);
}

// Browsers require a user gesture to start an audio context.
function enableSound() {
  if (muted || !window.AudioContext) return;
  try {
    audio ??= new AudioContext();
    if (audio.state === "suspended") audio.resume().catch(unavailable);
  } catch {
    unavailable();
  }
}

function unavailable() {
  muted = true;
  icon("sound", "Audio unavailable", "mute");
  byId("sound").disabled = true;
}

function sound() {
  if (!audio || muted) return;
  const ptr = engine.kin_sound();
  if (!ptr) return;
  const memory = engine.memory.buffer;
  const length = new DataView(memory).getUint32(ptr + 40, true) / 2;
  const samples = new Int16Array(memory, ptr + 44, length);
  const buffer = audio.createBuffer(1, length, 22050);
  const out = buffer.getChannelData(0);
  for (let i = 0; i < length; i++) out[i] = samples[i] / 32768;
  source?.stop();
  source = audio.createBufferSource();
  source.buffer = buffer;
  source.connect(audio.destination);
  source.start();
}

function layout() {
  width = stage.clientWidth;
  height = stage.clientHeight;
  ceiling = document.querySelector("header").getBoundingClientRect().bottom;
  bottom = byId("dock").getBoundingClientRect().top;
  portraitSize = Math.round(
    Math.min(width * 0.63, (bottom - ceiling) * 0.72, 440),
  );
  size = portraitSize;
  cat.style.width = size + "px";
  center();
  yarn.style.left = yarn.style.top = "";
  byId("ball").style.transform = "";
  const rect = yarn.getBoundingClientRect();
  ballRadius = rect.width * 0.31;
  ballX = rect.x + rect.width * 0.36;
  ballY = rect.y + rect.height * 0.45;
  dirty = true;
}

function center() {
  presenting = true;
  x = width * 0.5;
  y = (ceiling + bottom) * 0.5 + (bottom - ceiling) * 0.057;
  dirty = true;
}

function status() {
  const action = engine.kin_action();
  if (action === shown) return;
  shown = action;
  tricks.forEach((b) =>
    b.toggleAttribute("data-active", +b.dataset.act === action),
  );
  byId("hint").textContent = paused
    ? "Paused"
    : action === 0 || action === 3
      ? prompt
      : action === 6
        ? "Move or tap to wake up"
        : hints[action];
}

function draw() {
  const facing = engine.kin_facing(),
    look = engine.kin_look();
  // Center the cat on the hidden pointer, except when reaching out for yarn.
  const left =
    engine.kin_x() +
    (0.32 * size - (0.365 * size + ballRadius) * reach) * facing;
  const center =
    engine.kin_y() +
    (0.37 + 0.085 * look - (0.27 + 0.15 * look) * reach) * size +
    ballRadius * 0.73 * reach;
  const cx = clamp(left, size * 0.42, width - size * 0.42);
  const cy = clamp(center, ceiling + size * 0.29, bottom - size * 0.33);
  cat.style.transform = `translate3d(${cx - size / 2}px,${cy - size / 2}px,0)`;
  if (model) {
    const action = engine.kin_action();
    const pose = presenting && action !== 1 && action !== 2;
    model.draw(
      pet,
      action,
      engine.kin_phase(),
      engine.kin_time(),
      pose ? 0.32 : facing,
      pose ? 0.95 : look,
      true,
      engine.kin_roll_sign(),
    );
  } else {
    const w = fallback.width;
    const pixels = new Uint8ClampedArray(
      engine.memory.buffer,
      engine.kin_render(w),
      w * w * 4,
    );
    fallback.getContext("2d").putImageData(new ImageData(pixels, w, w), 0, 0);
  }
  status();
}

function tick(now) {
  frame = 0;
  if (!active()) return;
  frame = requestAnimationFrame(tick);
  const delay = engine.kin_delay();
  if (!dirty && delay > 16 && now - last + 1 < delay) return;
  const dt = last ? Math.min(0.12, (now - last) / 1000) : 1 / 60;
  last = now;
  // Keep a smaller footprint in motion and show the whole pose at the trick dock.
  const target = presenting ? portraitSize : Math.min(202, portraitSize * 0.64);
  size += (target - size) * (1 - Math.exp(-dt * 10));
  if (Math.abs(size - target) < 0.5) size = target;
  cat.style.width = size + "px";
  model?.setDetail(size > 250);
  engine.kin_tick(dt, x, y, held | impulse, Math.round(size));
  impulse = 0;
  dirty = false;
  reach += ((held & YARN ? 1 : 0) - reach) * (1 - Math.exp(-dt * 14));
  sound();
  draw();
}

function release() {
  held = 0;
  if (pointerId !== undefined && stage.hasPointerCapture(pointerId))
    stage.releasePointerCapture(pointerId);
  pointerId = undefined;
  dirty = true;
}

function sync() {
  if (!active()) {
    release();
    last = impulse = 0;
    source?.stop();
  } else if (!frame) frame = requestAnimationFrame(tick);
  stage.classList.toggle("live", active());
  icon(
    "hold",
    paused ? "Play playground" : "Pause playground",
    paused ? "play" : "pause",
  );
  shown = -1;
  status();
}

function play(action) {
  paused = false;
  enableSound();
  release();
  impulse = 0;
  center();
  // Move the input target before requesting sleep, so recentering cannot wake it.
  if (action === 6) engine.kin_tick(0.001, x, y, 0, size);
  engine.kin_play(action);
  sync();
}

function drag(px, py) {
  px = clamp(px, 32, width - 42);
  py = clamp(py, ceiling + 35, bottom - 38);
  rotation += (px - ballX) * 2;
  ballX = px;
  ballY = py;
  yarn.style.left = px + "px";
  yarn.style.top = py + "px";
  byId("ball").style.transform = "rotate(" + rotation + "deg)";
  yarn.querySelector("span").hidden = true;
}

function point(e) {
  if (!active() || !e.isPrimary) return;
  presenting = false;
  if (e.type === "pointerdown") {
    e.preventDefault();
    enableSound();
    pointerId = e.pointerId;
    stage.setPointerCapture(pointerId);
    held = e.target === yarn ? YARN : e.buttons & 7;
    impulse |= held;
  }
  if (held & YARN) {
    drag(e.clientX, e.clientY);
    x = ballX;
    y = ballY;
  } else {
    if (e.type === "pointermove") {
      // Chorded buttons produce pointermove instead of a second pointerdown.
      impulse |= e.buttons & 7 & ~held;
      held = e.buttons & 7;
    }
    x = e.clientX;
    y = e.clientY;
  }
  dirty = true;
}

function events() {
  stage.onpointerdown = stage.onpointermove = point;
  byId("quick").onpointerenter = () => {
    if (active() && !held) center();
  };
  stage.onpointerup =
    stage.onpointercancel =
    stage.onlostpointercapture =
      (e) => {
        if (e.pointerId === pointerId) release();
      };
  stage.oncontextmenu = stage.onauxclick = (e) => {
    if (active()) e.preventDefault();
  };
  stage.addEventListener(
    "wheel",
    (e) => {
      if (!active() || e.ctrlKey || held & YARN) return;
      e.preventDefault();
      impulse = (impulse & ~REVERSE) | WHEEL;
      if ((e.deltaY || e.deltaX) < 0) impulse |= REVERSE;
      dirty = true;
    },
    { passive: false },
  );
  yarn.onclick = (e) => {
    if (e.detail === 0) play(13);
  };
  byId("sound").onclick = () => {
    muted = !muted;
    icon(
      "sound",
      muted ? "Enable sounds" : "Mute sounds",
      muted ? "mute" : "loud",
    );
    if (muted) source?.stop();
    else {
      enableSound();
      if (!paused) play(14);
    }
  };
  byId("hold").onclick = () => {
    paused = !paused;
    sync();
  };
  byId("get").onclick = () => {
    modal.showModal();
    sync();
  };
  byId("close").onclick = () => modal.close();
  modal.onclose = sync;
  modal.onclick = (e) => {
    const box = modal.getBoundingClientRect();
    if (
      e.target === modal &&
      (e.clientX < box.left ||
        e.clientX > box.right ||
        e.clientY < box.top ||
        e.clientY > box.bottom)
    )
      modal.close();
  };
  for (const button of byId("pets").children) {
    button.onclick = () => {
      center();
      pet = +button.dataset.pet;
      for (const other of byId("pets").children)
        other.setAttribute("aria-pressed", other === button);
      cat.setAttribute(
        "aria-label",
        pet ? "Midnight the black cat" : "Ginger the orange cat",
      );
      engine.kin_pet(pet);
      source?.stop();
      draw();
    };
  }
  tricks.forEach(
    (button) => (button.onclick = () => play(+button.dataset.act)),
  );
  window.onkeydown = (e) => {
    if (modal.open || e.ctrlKey || e.altKey || e.metaKey || e.repeat) return;
    if (e.code === "Space" && e.target === document.body) {
      e.preventDefault();
      byId("hold").click();
    }
    if (e.code === "KeyM") byId("sound").click();
  };
  window.onblur = release;
  document.onvisibilitychange = sync;
  window.onresize = () => {
    layout();
    draw();
  };
}

function useFallback() {
  model = undefined;
  fallback.hidden = false;
  modelCanvas.hidden = true;
  draw();
}

async function start() {
  const script = document.createElement("script");
  script.src = window.pointerkinModelURL || "./model.bundle.js";
  const loaded = new Promise((resolve) => {
    script.onload = script.onerror = resolve;
  });
  document.head.append(script);
  const data = window.pointerkinWasm
    ? Uint8Array.from(atob(window.pointerkinWasm), (char) => char.charCodeAt(0))
    : await (await fetch("./kin.wasm")).arrayBuffer();
  const { instance } = await WebAssembly.instantiate(data);
  engine = instance.exports;
  layout();
  engine.kin_pet(pet);
  engine.kin_tick(0.01, x, y, 0, size);
  engine.kin_play(3);
  await loaded;
  if (window.Pointerkin3D) {
    try {
      model = window.Pointerkin3D.createModel(modelCanvas);
      modelCanvas.addEventListener("webglcontextlost", useFallback);
    } catch {
      useFallback();
    }
  } else useFallback();
  if (!window.AudioContext) unavailable();
  events();
  draw();
  sync();
}

start().catch((error) => {
  byId("error").hidden = false;
  stage.classList.remove("live");
  console.error(error);
});

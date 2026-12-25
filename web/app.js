"use strict";

const byId = (id) => document.getElementById(id);
const stage = byId("stage"),
  cat = byId("cat"),
  yarn = byId("yarn");
const actor = byId("actor"),
  context = actor.getContext("2d");
const volume = byId("volume"),
  level = volume.querySelector("input");
const scale = byId("size"),
  trail = byId("trail").firstElementChild;
const modal = byId("download");
const tricks = [...byId("quick").children];
const reduced = matchMedia("(prefers-reduced-motion: reduce)");
// Values shared with the action and input enums in core/kin.h.
const IDLE = 0,
  WALK = 1,
  RUN = 2,
  SIT = 3,
  LIE_DOWN = 5,
  SLEEP = 6,
  PAW_LEFT = 8,
  PAW_BOTH = 10,
  SPIN = 11,
  PURR = 12,
  STRETCH = 13,
  MEOW = 14;
const WHEEL = 8,
  REVERSE = 16,
  YARN = 32;

let engine, gain, audio, source, frame;
let pet = 1,
  paused = reduced.matches,
  muted = false;
let width, height, ceiling, bottom, size, x, y, pointerId;
let originX, originY;
let portraitSize,
  presenting = true;
let held = 0,
  impulse = 0,
  last = 0,
  dirty = true,
  shown = -1;
let ballX,
  ballY,
  rotation = 0,
  pixels,
  volumeTimer;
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
  if (!gain) {
    gain = audio.createGain();
    gain.connect(audio.destination);
  }
  gain.gain.value = level.valueAsNumber / 100;
  source.connect(gain);
  source.start();
}

function layout() {
  width = stage.clientWidth;
  height = stage.clientHeight;
  ceiling = document.querySelector("header").getBoundingClientRect().bottom;
  bottom = byId("dock").getBoundingClientRect().top;
  portraitSize = Math.round(
    Math.min(width * 0.75, (bottom - ceiling) * 0.81, 512),
  );
  if (presenting) {
    size = portraitSize;
    // Until the first pointer input, reflow moves the stage around the
    // resting cat. Feeding layout shifts into the gait would turn or wake it.
    originX = x = width / 2 - size * 0.217;
    originY = y = (ceiling + bottom) / 2 + size * 0.505;
  }
  home();
  dirty = true;
}

function status() {
  const action = engine.kin_action();
  if (action === shown) return;
  shown = action;
  const selected =
    action === SLEEP
      ? LIE_DOWN
      : action === IDLE || action === RUN || action === SIT
        ? WALK
        : action;
  tricks.forEach((b) =>
    b.toggleAttribute("data-active", +b.dataset.act === selected),
  );
}

// Draw the dock once per coat, using the same poses as the live cat.
function portraits() {
  const samplePhase = { [SPIN]: 0.73, [WALK]: 0.14, [PURR]: 0.08 };
  for (const button of [...tricks, ...byId("pets").children]) {
    const canvas = button.querySelector("canvas");
    const coat = Number(button.dataset.pet ?? pet);
    let action = Number(button.dataset.act ?? SIT);
    if (action === LIE_DOWN) action = SLEEP;
    const tap = action >= PAW_LEFT && action <= PAW_BOTH;
    const phase = tap ? 0.255 : (samplePhase[action] ?? 0.48);
    const facing = tap ? 0 : -0.54;
    const n = (canvas.width = canvas.height = 144);
    const ptr = engine.kin_preview(
      n,
      coat,
      action,
      phase,
      facing,
      Math.sqrt(1 - facing * facing),
    );
    const data = new Uint8ClampedArray(engine.memory.buffer, ptr, n * n * 4);
    canvas.getContext("2d").putImageData(new ImageData(data, n, n), 0, 0);
  }
}

function draw() {
  const cx = clamp(originX + engine.kin_x(), size * 0.49, width - size * 0.49);
  const cy = clamp(
    originY + engine.kin_y(),
    ceiling + size * 0.48,
    bottom - size * 0.48,
  );
  cat.style.transform = `translate3d(${cx - size / 2}px,${cy - size / 2}px,0)`;
  cat.style.width = size + "px";
  // Supersample small cursors, bounding both the raster cost and the canvas allocation.
  const n = Math.min(
    512,
    Math.ceil((size * Math.max(1.5, devicePixelRatio)) / 16) * 16,
  );
  const ptr = engine.kin_render(n);
  if (!pixels || pixels.width !== n) {
    actor.width = actor.height = n;
    pixels = new ImageData(
      new Uint8ClampedArray(engine.memory.buffer, ptr, n * n * 4),
      n,
      n,
    );
  }
  context.putImageData(pixels, 0, 0);
  if (held & YARN || engine.kin_action() === STRETCH) {
    const dir = engine.kin_facing() < 0 ? -1 : 1;
    const pawX = cx + dir * 0.24 * size,
      pawY = cy + size * 0.31;
    if (!(held & YARN)) drag(pawX + dir * size * 0.19, pawY);
    trail.setAttribute(
      "d",
      `M${pawX} ${pawY} Q${(pawX + ballX) / 2} ${Math.max(pawY, ballY) + 20} ${ballX} ${ballY}`,
    );
  } else if (trail.hasAttribute("d")) home();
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
  const target = presenting
    ? portraitSize
    : Math.min(scale.valueAsNumber, portraitSize);
  size += (target - size) * (1 - Math.exp(-dt * 12));
  if (Math.abs(size - target) < 0.5) size = target;
  engine.kin_tick(
    dt,
    x - originX,
    y - originY,
    held | impulse,
    Math.round(size),
  );
  impulse = 0;
  dirty = false;
  sound();
  draw();
}

function release() {
  if (held & YARN) {
    home();
    impulse &= ~YARN;
  }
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
    home();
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
  if (action === MEOW) showVolume();
  engine.kin_play(action);
  sync();
}

function showVolume() {
  volume.hidden = false;
  clearTimeout(volumeTimer);
  volumeTimer = setTimeout(() => {
    if (!volume.matches(":hover,:focus-within")) volume.hidden = true;
  }, 2600);
}
function home() {
  trail.removeAttribute("d");
  drag(
    width * (x > width * 0.61 ? 0.24 : 0.74),
    ceiling + (bottom - ceiling) * (width > 620 ? 0.715 : 0.76),
  );
}
function drag(px, py) {
  px = clamp(px, 26, width - 46);
  py = clamp(py, ceiling + 27, bottom - 27);
  rotation += (px - (ballX ?? px)) * 2;
  ballX = px;
  ballY = py;
  yarn.style.left = px + "px";
  yarn.style.top = py + "px";
  byId("ball").style.transform = "rotate(" + rotation + "deg)";
}

function point(e) {
  if (!active() || !e.isPrimary) return;
  presenting = false;
  if (e.type === "pointerdown") {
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
  scale.oninput = () => {
    presenting = false;
    dirty = true;
    if (paused) {
      size = Math.min(scale.valueAsNumber, portraitSize);
      draw();
    }
  };
  level.oninput = () => {
    showVolume();
    if (gain) gain.gain.value = level.valueAsNumber / 100;
    if (muted && level.valueAsNumber) byId("sound").click();
    else if (!paused && engine.kin_action() !== MEOW) play(MEOW);
  };
  volume.onpointerleave = volume.onfocusout = showVolume;
  stage.onpointerup =
    stage.onpointercancel =
    stage.onlostpointercapture =
      (e) => {
        if (e.pointerId === pointerId) release();
      };
  stage.addEventListener(
    "wheel",
    (e) => {
      if (!active() || e.ctrlKey || held & YARN) return;
      impulse = (impulse & ~REVERSE) | WHEEL;
      if ((e.deltaY || e.deltaX) < 0) impulse |= REVERSE;
      dirty = true;
    },
    { passive: true },
  );
  yarn.onclick = (e) => {
    if (e.detail === 0) play(STRETCH);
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
      if (!level.valueAsNumber) level.value = 75;
      enableSound();
      if (!paused) play(MEOW);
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
      release();
      pet = +button.dataset.pet;
      for (const other of byId("pets").children)
        other.setAttribute("aria-pressed", other === button);
      cat.setAttribute(
        "aria-label",
        pet ? "Midnight the black cat" : "Ginger the orange cat",
      );
      engine.kin_pet(pet);
      if (presenting) engine.kin_play(SIT);
      portraits();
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
    release();
    layout();
    draw();
  };
}

async function start() {
  const data = window.pointerkinWasm
    ? Uint8Array.from(atob(window.pointerkinWasm), (char) => char.charCodeAt(0))
    : await (await fetch("./kin.wasm")).arrayBuffer();
  const { instance } = await WebAssembly.instantiate(data);
  engine = instance.exports;
  layout();
  engine.kin_pet(pet);
  engine.kin_tick(0.01, 0, 0, 0, size);
  engine.kin_play(SIT);
  portraits();
  engine.kin_tick(0.16, 0, 0, 0, size);
  engine.kin_tick(0.16, 0, 0, 0, size);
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

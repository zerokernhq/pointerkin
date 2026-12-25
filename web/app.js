"use strict";

const byId = (id) => document.getElementById(id);
const stage = byId("stage"),
  cat = byId("cat");
const actor = byId("actor"),
  context = actor.getContext("2d");
const volume = byId("volume"),
  level = volume.querySelector("input");
const scale = byId("size");
const room = byId("playground");
const download = byId("download");
const settings = byId("settings-panel");
const options = byId("options");
const tricks = [...byId("quick").children];
const reduced = matchMedia("(prefers-reduced-motion: reduce)");
// Values shared with the action and input enums in core/kin.h.
const SIT = 3,
  LIE_DOWN = 5,
  SLEEP = 6,
  PAW_LEFT = 8,
  PAW_RIGHT = 9,
  PAW_BOTH = 10,
  ROLL = 15,
  MEOW = 14;
const WHEEL = 8,
  REVERSE = 16;

let engine, gain, audio, source, frame;
let pet = 1,
  paused = reduced.matches,
  muted = false;
let width, height, size, x, y, pointerId;
let originX, originY;
let portraitSize,
  presenting = true;
let held = 0,
  impulse = 0,
  last = 0,
  dirty = true,
  shown = -1;
let pixels, volumeTimer;
let inView = false;
const expanded = () => location.hash === "#playground";
const clamp = (x, low, high) => Math.min(high, Math.max(low, x));
const active = () => inView && !paused && !document.hidden && !download.open;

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
  portraitSize = Math.round(Math.min(width * 0.72, height * 0.93, 512));
  if (!presenting) size = Math.min(scale.valueAsNumber, portraitSize);
  if (presenting) {
    size = portraitSize;
    // Until the first pointer input, reflow moves the stage around the
    // resting cat. Feeding layout shifts into the gait would turn or wake it.
    originX = x = width / 2 - size * 0.217;
    originY = y = height / 2 + size * 0.505;
  }
  dirty = true;
}

function status() {
  const action = engine.kin_action();
  if (action === shown) return;
  shown = action;
  const selected = action === SLEEP ? LIE_DOWN : action;
  tricks.forEach((b) =>
    b.toggleAttribute("data-active", +b.dataset.act === selected),
  );
}

// Use the same poses as the live cat but keep the controls still.
function preview(button, coat, action, phase, turn) {
  const canvas = button.querySelector("canvas");
  const n = (canvas.width = canvas.height = 144);
  const ptr = engine.kin_preview(
    n,
    coat,
    action,
    phase,
    turn,
    Math.sqrt(1 - turn * turn),
  );
  const data = new Uint8ClampedArray(engine.memory.buffer, ptr, n * n * 4);
  canvas.getContext("2d").putImageData(new ImageData(data, n, n), 0, 0);
}

function poses() {
  for (const button of tricks) {
    const { act, phase, turn } = button.dataset;
    preview(button, pet, +act, +phase, +turn);
  }
}

function draw() {
  // The stage can collapse briefly when switching to the full playground.
  // Keep the current bitmap until ResizeObserver supplies a drawable size.
  if (!size) return;
  const cx = clamp(originX + engine.kin_x(), size * 0.49, width - size * 0.49);
  const cy = clamp(originY + engine.kin_y(), size * 0.48, height - size * 0.48);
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
  touches.clear();
  cancelTap();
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
    if (frame) cancelAnimationFrame(frame);
    frame = 0;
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
  if (!expanded()) {
    const bounds = cat.getBoundingClientRect();
    if (bounds.bottom < size / 2 || bounds.top > innerHeight - size / 2)
      cat.scrollIntoView({ block: "center" });
  }
  paused = false;
  enableSound();
  release();
  impulse = 0;
  if (action === MEOW) showVolume();
  else setSettings(false);
  engine.kin_play(action);
  sync();
}

function setSettings(open) {
  clearTimeout(volumeTimer);
  settings.inert = !open;
  byId("pets").inert = open;
  options.setAttribute("aria-expanded", open);
}
function showVolume() {
  setSettings(true);
  volumeTimer = setTimeout(() => {
    if (!settings.matches(":focus-within")) setSettings(false);
  }, 1800);
}
// Wait for release before swatting on touch. A drag, hold or chord
// supersedes the tap, so a single gesture only produces one sound.
const touches = new Set();
let longPress, tapStart;
function cancelTap() {
  clearTimeout(longPress);
  tapStart = undefined;
}

function touchDown(e) {
  touches.add(e.pointerId);
  if (touches.size === 1) {
    tapStart = { x: e.clientX, y: e.clientY };
    longPress = setTimeout(() => {
      cancelTap();
      engine.kin_play(PAW_RIGHT);
      dirty = true;
    }, 440);
  } else {
    cancelTap();
    if (touches.size === 2) engine.kin_play(ROLL);
    if (touches.size === 3) engine.kin_play(PAW_BOTH);
  }
}

function point(e) {
  if (!active()) return;
  const touch = e.pointerType === "touch";
  if (!touch && !e.isPrimary) return;
  if (e.type === "pointerdown") {
    room.focus({ preventScroll: true });
    setSettings(false);
    enableSound();
    stage.setPointerCapture(e.pointerId);
    if (e.isPrimary) {
      pointerId = e.pointerId;
      held = touch ? 0 : e.buttons & 7;
      impulse |= held;
    }
    if (touch) touchDown(e);
  }
  if (!e.isPrimary || (touch && e.pointerId !== pointerId)) return;
  presenting = false;
  if (touch) {
    if (touches.size > 1) return;
    if (
      tapStart &&
      Math.hypot(e.clientX - tapStart.x, e.clientY - tapStart.y) > 9
    )
      cancelTap();
  } else if (e.type === "pointermove") {
    // Chorded buttons produce pointermove instead of a second pointerdown.
    impulse |= e.buttons & 7 & ~held;
    held = e.buttons & 7;
  }
  const bounds = stage.getBoundingClientRect();
  x = e.clientX - bounds.left;
  y = e.clientY - bounds.top;
  dirty = true;
}

function endPoint(e) {
  touches.delete(e.pointerId);
  if (e.pointerId !== pointerId) return;
  if (tapStart && e.type === "pointerup") engine.kin_play(PAW_LEFT);
  release();
}

function events() {
  stage.onpointerdown = stage.onpointermove = point;
  // A fast drag can start a browser fling and swallow the next toolbar tap.
  // Only the active play surface handles gestures itself.
  stage.addEventListener(
    "touchstart",
    (event) => {
      if (expanded() && active() && event.cancelable) event.preventDefault();
    },
    { passive: false },
  );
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
  options.onclick = () => setSettings(settings.inert);
  stage.onpointerup =
    stage.onpointercancel =
    stage.onlostpointercapture =
      endPoint;
  stage.oncontextmenu = (e) => {
    if (e.pointerType === "touch") e.preventDefault();
  };
  stage.addEventListener(
    "wheel",
    (e) => {
      if (!active() || !expanded() || e.ctrlKey) return;
      impulse = (impulse & ~REVERSE) | WHEEL;
      if ((e.deltaY || e.deltaX) < 0) impulse |= REVERSE;
      dirty = true;
    },
    { passive: true },
  );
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
  for (const button of byId("pets").children) {
    button.onclick = () => {
      release();
      selectPet(button);
      poses();
      if (presenting) engine.kin_play(SIT);
      setSettings(false);
      source?.stop();
      draw();
    };
  }
  for (const button of tricks) button.onclick = () => play(+button.dataset.act);
  window.onkeydown = (e) => {
    if (
      !inView ||
      download.open ||
      (!expanded() && !room.contains(document.activeElement)) ||
      e.ctrlKey ||
      e.altKey ||
      e.metaKey ||
      e.repeat
    )
      return;
    if (e.code === "Escape") setSettings(false);
    if (
      e.code === "Space" &&
      (e.target === document.body || e.target === room)
    ) {
      e.preventDefault();
      byId("hold").click();
    }
    if (e.code === "KeyM") byId("sound").click();
  };
  window.onblur = release;
  document.onvisibilitychange = sync;
  new ResizeObserver(() => {
    release();
    layout();
    draw();
  }).observe(stage);
}

function selectPet(button) {
  pet = +button.dataset.pet;
  for (const other of byId("pets").children)
    other.setAttribute("aria-pressed", other === button);
  cat.setAttribute("aria-label", button.title);
  engine.kin_pet(pet);
}

async function start() {
  const data = window.pointerkinWasm
    ? Uint8Array.from(atob(window.pointerkinWasm), (char) => char.charCodeAt(0))
    : await (await fetch("./kin.wasm")).arrayBuffer();
  const { instance } = await WebAssembly.instantiate(data);
  engine = instance.exports;
  layout();
  const name = new URLSearchParams(location.search).get("pet")?.toLowerCase();
  const requested = [...byId("pets").children].find(
    (button) => button.textContent.trim().toLowerCase() === name,
  );
  selectPet(requested ?? byId("pets").querySelector('[aria-pressed="true"]'));
  engine.kin_tick(0.01, 0, 0, 0, size);
  engine.kin_play(SIT);
  for (const button of byId("pets").children)
    preview(button, +button.dataset.pet, SIT, 0.44, -0.32);
  poses();
  engine.kin_tick(0.16, 0, 0, 0, size);
  engine.kin_tick(0.16, 0, 0, 0, size);
  if (!window.AudioContext) unavailable();
  events();
  draw();
  sync();
}

const menu = byId("menu"),
  links = byId("links");
function showMenu(open) {
  links.classList.toggle("open", open);
  menu.setAttribute("aria-expanded", open);
}
menu.onclick = (event) => {
  const open = !links.classList.contains("open");
  showMenu(open);
  if (open && event.detail === 0) links.firstElementChild.focus();
};
document.addEventListener("click", (e) => {
  if (!menu.contains(e.target)) showMenu(false);
});
document.addEventListener("keydown", (e) => {
  if (e.code === "Escape" && links.classList.contains("open")) {
    showMenu(false);
    menu.focus();
  }
});
function showDownloads(platform) {
  if (platform) byId(platform).open = true;
  if (!download.open) download.showModal();
  byId("builds").scrollTop = 0;
  if (platform) {
    const link = download.querySelector(`[data-platform="${platform}"]`);
    if (link.href) link.focus({ preventScroll: true });
    link.scrollIntoView({ block: "nearest" });
  }
  if (engine) sync();
}

async function downloadCount(tag, files) {
  const response = await fetch("./api/downloads");
  if (!response.ok) return;
  const data = await response.json();
  if (data.tag !== tag || !data.counts) return;
  let total = 0;
  for (const file of Object.keys(files)) {
    const count = data.counts[file];
    if (!Number.isSafeInteger(count) || count < 0) return;
    total += count;
  }
  return total;
}

async function loadRelease() {
  if (location.protocol === "file:") return;
  try {
    const response = await fetch("./release.json");
    if (!response.ok) return;
    const { tag, files, downloads } = await response.json();
    if (
      typeof tag !== "string" ||
      !/^[a-z0-9][a-z0-9._+-]{0,127}$/i.test(tag) ||
      !files ||
      typeof files !== "object"
    )
      return;
    // Pin every file and its checksums to the same release even during an update.
    const repo = byId("repository");
    const version = encodeURIComponent(tag);
    const base = repo.href + "/releases/download/" + version + "/";
    const dmg = "pointerkin-macos-universal.dmg";
    let available = 0;
    for (const link of download.querySelectorAll("[data-file]")) {
      const mac = link.id === "mac";
      const file = mac && files[dmg] ? dmg : link.dataset.file;
      const bytes = files[file];
      if (!Number.isSafeInteger(bytes) || bytes <= 0) continue;
      const label = link.querySelector("small");
      if (mac) {
        const native = file === dmg;
        byId("mac-note").hidden = byId("mac-source").hidden = native;
        byId("mac-dmg").hidden = !native;
        label.textContent = native ? "Universal DMG" : "Build on Mac";
      }
      label.textContent +=
        "\u2003" + Math.max(1, Math.round(bytes / 1024)) + " KiB";
      link.href = base + file;
      link.removeAttribute("aria-disabled");
      available++;
    }
    if (!available) return;
    for (const missing of download.querySelectorAll(
      "[data-file][aria-disabled]",
    )) {
      missing.querySelector("small").textContent =
        "Unavailable in this release";
    }
    byId("availability").textContent = "GitHub Release " + tag;
    byId("try-now").hidden = true;
    for (const link of document.querySelectorAll(".checksums")) {
      link.href = base + "SHA256SUMS";
      link.hidden = false;
    }
    byId("license").href = repo.href + "/blob/" + version + "/LICENSE";
    byId("license").hidden = false;
    // Production ships the release manifest with the site so API outages
    // cannot disable downloads. The local server already provides the count.
    const total = byId("total");
    total.textContent = tag;
    const count = downloads ?? (await downloadCount(tag, files));
    if (!Number.isSafeInteger(count) || count < 0) return;
    total.textContent =
      count.toLocaleString() + (count === 1 ? " download" : " downloads");
    total.title = "GitHub downloads for " + tag;
  } catch {
    // Keep the existing GitHub links if the site is offline.
  }
}

loadRelease();
byId("get").onclick = () => showDownloads();
byId("try-now").onclick = () => download.close();
for (const button of document.querySelectorAll(".actions [data-platform]")) {
  button.onclick = () => showDownloads(button.dataset.platform);
}
download.onclose = () => {
  for (const item of download.querySelectorAll("details[open]"))
    item.open = false;
  if (engine) sync();
};
byId("close").onclick = () => download.close();
download.onclick = (e) => {
  if (e.target !== download) return;
  const box = download.getBoundingClientRect();
  if (
    e.clientX < box.left ||
    e.clientX > box.right ||
    e.clientY < box.top ||
    e.clientY > box.bottom
  )
    download.close();
};

// Draw the stills once and only animate when the play surface is visible.
new IntersectionObserver((entries) => {
  inView = entries.at(-1).isIntersecting;
  if (engine) sync();
}).observe(stage);
start().catch(() => {
  for (const control of room.querySelectorAll("button, input"))
    control.disabled = true;
  byId("error").hidden = false;
  byId("retry").disabled = false;
  byId("retry").onclick = () => location.reload();
  stage.classList.remove("live");
});

function navigate() {
  showMenu(false);
  setSettings(false);
  if (expanded() || location.hash === "#home") window.scrollTo(0, 0);
  if (expanded()) room.focus({ preventScroll: true });
}
window.addEventListener("hashchange", navigate);
navigate();

const assert = require("node:assert/strict");
const { readFileSync, statSync } = require("node:fs");
const { join } = require("node:path");

const web = join(__dirname, "..", "web");
const read = (file) => readFileSync(join(web, file), "utf8");

// Run against the packaged site so a missing icon, font or download fails CI.
const html = read("index.html");
const assets = [
  ...html.matchAll(/(?:src|href)="(\.\/[^"]+)"/g),
  ...read("style.css").matchAll(/url\("([^"]+)"\)/g),
];
for (const [, file] of assets) assert(statSync(join(web, file)).size > 0, file);

const wasm = new WebAssembly.Module(readFileSync(join(web, "kin.wasm")));
const engine = new WebAssembly.Instance(wasm).exports;
for (const [, name] of read("app.js").matchAll(/engine\.(kin_\w+)/g))
  assert.equal(typeof engine[name], "function", name);

const size = 72;
engine.kin_tick(1 / 60, 0, 0, 0, size);
for (const [, pet] of html.matchAll(/data-pet="(\d+)"/g)) {
  engine.kin_pet(Number(pet));
  for (const [, action] of html.matchAll(/data-act="(\d+)"/g)) {
    engine.kin_play(Number(action));
    engine.kin_tick(1 / 60, 0, 0, 0, size);
    assert.equal(engine.kin_action(), Number(action));
    const ptr = engine.kin_render(size);
    assert(
      ptr &&
        new Uint32Array(engine.memory.buffer, ptr, size * size).some(Boolean),
    );
  }
}

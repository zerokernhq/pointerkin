const assert = require("node:assert/strict");
const { readFileSync, statSync } = require("node:fs");
const { createHash } = require("node:crypto");
const { join } = require("node:path");
const { test } = require("node:test");

const web = join(__dirname, "..", "web");
const read = (file) => readFileSync(join(web, file), "utf8");

// Run against the packaged site so a missing icon or font fails CI.
const html = read("index.html");
assert(html.includes('href="https://github.com/zerokernhq/pointerkin"'));
const assets = [
  ...html.matchAll(/(?:src|href)="(\.\/[^"]+)"/g),
  ...read("style.css").matchAll(/url\("([^"]+)"\)/g),
];
for (const [, file] of assets) assert(statSync(join(web, file)).size > 0, file);

// Only the GitHub release can supply downloads, never the playground directory.
assert(!assets.some(([, url]) => url.startsWith("./downloads/")));
assert(!html.match(/href="[^"]*pointerkin-(windows|macos|linux)/));
const webOnly = process.argv.includes("--web-only");
const packaged = join(__dirname, "..", "build", "downloads");
const manifest = webOnly
  ? []
  : readFileSync(join(packaged, "SHA256SUMS"), "utf8").trim().split("\n");
for (const [file, magic] of [
  ["pointerkin-windows-x64.exe", "4d5a"],
  ["pointerkin-linux-x64", "7f454c46"],
  ["pointerkin-macos.command", "23212f62696e2f7368"],
]) {
  assert(html.includes(`data-file="${file}"`), file);
  if (webOnly) continue;
  const bytes = readFileSync(join(packaged, file));
  assert.equal(bytes.toString("hex", 0, magic.length / 2), magic, file);
  const hash = createHash("sha256").update(bytes).digest("hex");
  assert(
    manifest.includes(hash + "  " + file),
    `Checksum mismatch for ${file}`,
  );
}

const wasm = new WebAssembly.Module(readFileSync(join(web, "kin.wasm")));
const engine = new WebAssembly.Instance(wasm).exports;
for (const [, name] of read("app.js").matchAll(/engine\.(kin_\w+)/g))
  assert.equal(typeof engine[name], "function", name);

const size = 72;
engine.kin_tick(1 / 60, 0, 0, 0, size);
const pets = [...html.matchAll(/data-pet="(\d+)"/g)].map((m) => Number(m[1]));
assert.deepEqual(
  pets.toSorted((a, b) => a - b),
  [0, 1, 2, 3, 4, 5],
);
for (const pet of pets) {
  engine.kin_pet(pet);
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

test("download totals use a fixed public release without visitor credentials", async (t) => {
  const { default: api } = await import("../api/downloads.mjs");
  const request = new Request("https://example.org/api/downloads?tag=other", {
    headers: { Cookie: "visitor=test" },
  });
  const upstream = t.mock.method(globalThis, "fetch", async (url, options) => {
    assert.equal(
      url,
      "https://api.github.com/repos/zerokernhq/pointerkin/releases/latest",
    );
    assert.deepEqual(options.headers, { "User-Agent": "Pointerkin" });
    return Response.json({
      tag_name: "v1",
      assets: [
        { name: "pointerkin-linux-x64", state: "uploaded", download_count: 2 },
        { name: "partial", state: "new", download_count: 3 },
      ],
    });
  });
  assert.equal(
    (await api.fetch(new Request(request, { method: "POST" }))).status,
    405,
  );
  assert.equal(upstream.mock.callCount(), 0);
  const response = await api.fetch(request);
  assert.deepEqual(await response.json(), {
    tag: "v1",
    counts: { "pointerkin-linux-x64": 2 },
  });
  upstream.mock.mockImplementation(
    async () => new Response(null, { status: 403 }),
  );
  assert.equal((await api.fetch(request)).status, 503);
});

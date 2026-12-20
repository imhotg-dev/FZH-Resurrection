import assert from "node:assert/strict";
import { test } from "node:test";
import { estimate, extraMb, tone } from "../src/ui/memory.ts";

test("default settings on a 32 GB PC with a 16 GB card fit", () => {
  const m = estimate("1.0", "none", 32768, 16376);
  assert.equal(m.usedMb, 4014);
  assert.equal(m.givenMb, 8704);
  assert.equal(m.ramGb, 11.25);
  assert.ok(Math.abs(m.vramGb - 2.45) < 1e-9);
  assert.equal(m.verdict, "fits");
  assert.deepEqual(estimate("1.0", "none", 32768, 16376, "1200"), m);
});

test("texture memory past the game's 1200 MB adds to the video memory", () => {
  const base = estimate("1.0", "none", 32768, 16376);
  const more = estimate("1.0", "none", 32768, 16376, "3000");
  assert.ok(Math.abs(more.vramGb - base.vramGb - 1800 / 1024) < 1e-9);
  assert.ok(Math.abs(estimate("1.0", "none", 32768, 16376, "1000").vramGb - base.vramGb + 200 / 1024) < 1e-9);
  assert.equal(more.ramGb, base.ramGb);
  assert.equal(estimate("2.0", "msaa", 32768, 8192, "3000").verdict, "card");
  assert.equal(estimate("1.0", "none", 32768, 5120).verdict, "fits");
  assert.equal(estimate("1.0", "none", 32768, 5120, "3000").verdict, "close");
});

test("the emulator's extra memory follows its formula below 15 GB of RAM", () => {
  assert.equal(extraMb(0, 15360), 4096);
  assert.equal(extraMb(0, 8192), 256);
  assert.equal(extraMb(0, null), 256);
  assert.equal(extraMb(-600, 8192), 0);
  assert.equal(extraMb(3450, null), 3584);
  assert.equal(extraMb(9000, 8192), 4096);
});

test("a low density uses less than the game's base", () => {
  assert.equal(estimate("0.5", "none", 32768, 16376).usedMb, 4014 - 336);
  assert.equal(estimate("0.5", "msaa", 32768, 16376).usedMb, 4014 - 405);
});

test("verdicts, first match wins", () => {
  assert.equal(estimate("2.5", "msaa", 32768, 4096).verdict, "game");
  assert.equal(estimate("2.0", "msaa", null, null).verdict, "close");
  assert.equal(estimate("2.0", "msaa", 32768, 8192).verdict, "card");
  assert.equal(estimate("1.0", "none", 6144, 8192).verdict, "ram");
  assert.equal(estimate("1.0", "none", 8192, 16376).verdict, "close");
  assert.equal(estimate("2.0", "msaa", 32768, 16376).verdict, "fits");
  assert.equal(estimate("1.0", "none", null, null).verdict, "fits");
});

test("unknown amounts have no ratio", () => {
  const m = estimate("1.0", "taa", null, null);
  assert.equal(m.ramRatio, null);
  assert.equal(m.vramRatio, null);
});

test("colours by ratio", () => {
  assert.equal(tone(0.75), "ok");
  assert.equal(tone(0.76), "warn");
  assert.equal(tone(0.95), "warn");
  assert.equal(tone(0.96), "bad");
});

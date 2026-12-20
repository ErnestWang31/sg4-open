/*
 * Unit test of the JavaScript protocol block in web/sg4-logger.html.
 * It decodes bytes made by the firmware encoder (gen_vectors.c) and checks
 * the strain equations.
 * Usage: node test_js_decoder.js <folder with vectors.bin and vectors.json> [path to sg4-logger.html]
 */
"use strict";
const fs = require("fs");
const path = require("path");
const assert = require("assert");

const dir = process.argv[2] || ".";
const htmlPath = process.argv[3] || path.join(__dirname, "..", "..", "web", "sg4-logger.html");
const html = fs.readFileSync(htmlPath, "utf8");
const m = html.match(/\/\* ==== BEGIN SG4 PROTOCOL[\s\S]*?==== END SG4 PROTOCOL =+ \*\//);
assert(m, "protocol block not found in the page");
const { SG4, SG4DemoBoard } = new Function(m[0] + "\nreturn { SG4, SG4DemoBoard };")();

let checks = 0;
const eq = (a, b, msg) => { checks++; assert.deepStrictEqual(a, b, msg); };
const near = (a, b, tol, msg) => { checks++; assert(Math.abs(a - b) <= tol, (msg || "") + " got " + a + " expected " + b); };

/* 1. CRC: standard check value of CRC-16/CCITT-FALSE, and the seed. */
eq(SG4.crc16(new TextEncoder().encode("123456789"), 0, 9), 0x29B1);
eq(SG4.crc16(new Uint8Array(0), 0, 0), 0xFFFF);

/* 2. Decode the firmware byte stream, in three different chunkings. */
const bin = new Uint8Array(fs.readFileSync(path.join(dir, "vectors.bin")));
const expected = JSON.parse(fs.readFileSync(path.join(dir, "vectors.json"), "utf8"));
const want = expected.packets.filter((p) => p.type !== "note" && !(p.type === "data" && p.seq === expected.damaged_seq));

for (const chunk of [bin.length, 1, 7, 64, 300]) {
  const got = [];
  const dec = new SG4.Decoder(
    (d) => got.push({ type: "data", seq: d.seq, flags: d.flags, osr: d.osr, gains: d.gains,
                      samples: Array.from({ length: d.nsamp }, (_, i) => Array.from(d.codes.subarray(i * 5, i * 5 + 5))) }),
    (t) => got.push({ type: "text", text: t }));
  for (let i = 0; i < bin.length; i += chunk) dec.push(bin.subarray(i, Math.min(bin.length, i + chunk)));
  eq(got.length, want.length, "packet count, chunk " + chunk);
  for (let i = 0; i < want.length; i++) eq(got[i], want[i], "packet " + i + ", chunk " + chunk);
  assert(dec.badCrc >= 1, "the damaged packet must be counted");
  checks++;
  eq(dec.len, 0, "nothing left in the buffer");
}

/* 3. JavaScript encoder makes the same bytes as the firmware encoder. */
{
  const rebuilt = [];
  for (const p of want) {
    if (p.type === "text") rebuilt.push(SG4.encodeText(p.text));
    else rebuilt.push(SG4.encodeData(p.seq, p.flags, p.gains, p.osr, Int32Array.from(p.samples.flat())));
  }
  // every rebuilt packet must appear byte for byte in the firmware stream
  const hay = Buffer.from(bin);
  for (const r of rebuilt) { checks++; assert(hay.indexOf(Buffer.from(r)) >= 0, "encoder output differs from the firmware"); }
}

/* 4. Status line parsing. */
{
  const st = want.find((p) => p.type === "text" && p.text.startsWith("st "));
  const s = SG4.parseKeyValues(st.text);
  eq(s.fw, "1.0.0"); eq(s.osr, 4096); eq(s.fmod, 4093750); eq(s.rate_mhz, 999451);
  eq(s.exc, 1); eq(s.fault, "none"); eq(s.gain, "32,32,32,32"); eq(s.exc_mv, 2500); eq(s.missed, 0);
}

/* 5. Scaling. ADS131M08 Table 8-1: full scale is 37.5 mV at gain 32, 150 mV at gain 8. */
near(SG4.codeToVolts(8388608, 32), 0.0375, 1e-12);
near(SG4.codeToVolts(-8388608, 8), -0.150, 1e-12);
near(SG4.codeToExcitation(6657625, 8), 2.5, 1e-6);        // same code as in the firmware test

/* 6. Strain equations against the bridge circuit itself.
 * Gauge 1 from EX+ to S+ with resistance R(1 + GF e). Positive e = tension. */
{
  const gf = 2.1;
  for (const e of [-3000e-6, -100e-6, 0, 1e-6, 500e-6, 5000e-6]) {
    const x = gf * e;
    // quarter: lower arm fixed, S- at one half
    near(SG4.strainFromRatio("quarter", 1 / (2 + x) - 0.5, gf), e, 1e-12, "quarter");
    // half: lower gauge has the opposite strain
    near(SG4.strainFromRatio("half", (1 - x) / 2 - 0.5, gf), e, 1e-12, "half");
    // full: S+ = (1 - x)/2, S- = (1 + x)/2
    near(SG4.strainFromRatio("full", (1 - x) / 2 - (1 + x) / 2, gf), e, 1e-12, "full");
  }
  // sign convention: tension in gauge 1 gives a negative ratio and a positive strain
  checks++; assert(SG4.strainFromRatio("quarter", -0.001, 2) > 0);
}

/* 7. Shunt step: 100 kohm across the S+ to EX- arm. */
{
  for (const r of [120, 350]) {
    const rp = r * 100000 / (r + 100000);
    near(SG4.shuntStep(r), rp / (r + rp) - 0.5, 1e-15, "shunt " + r);
  }
  near(SG4.shuntStep(120) * 1000, -0.29982, 1e-5);          // mV/V
  near(SG4.shuntStep(350) * 1000, -0.87347, 1e-5);
  // The step read as quarter-bridge strain equals Rg / (GF Rs), the classic
  // shunt calibration value (600 microstrain for 120 ohm, GF 2, 100 kohm).
  near(SG4.strainFromRatio("quarter", SG4.shuntStep(120), 2) * 1e6, 600, 1e-6);
  near(SG4.strainFromRatio("quarter", SG4.shuntStep(350), 2) * 1e6, 1750, 1e-6);
}

/* 8. Demo board: its packets decode, the sequence is continuous, and the
 * decoded strain matches what the demo put in. */
{
  let now = 0;
  const pk = [], texts = [];
  const dec = new SG4.Decoder((d) => pk.push(d), (t) => texts.push(t));
  const board = new SG4DemoBoard((b) => dec.push(b), () => now);
  board.offset = [0, 0, 0, 0];
  board.command("bridge 1 quarter"); board.command("bridge 2 half"); board.command("bridge 3 full");
  board.command("exc on"); board.command("start");
  for (let i = 0; i < 100; i++) { now += 0.02; board.tick(); }
  eq(texts.filter((t) => t.startsWith("ok")).length, 5);
  let next = pk[0].seq, n = 0, worst = 0;
  const types = ["quarter", "half", "full"];
  for (const d of pk) {
    eq(d.seq, next, "demo sequence"); next += d.nsamp;
    for (let i = 0; i < d.nsamp; i++, n++) {
      const t = (d.seq + i + 1) / board.rate();
      const vexc = SG4.codeToExcitation(d.codes[i * 5 + 4], d.gains[4]);
      for (let c = 0; c < 3; c++) {
        const ratio = SG4.codeToVolts(d.codes[i * 5 + c], d.gains[c]) / vexc;
        const err = Math.abs(SG4.strainFromRatio(types[c], ratio, 2.0) - board.strain(c, t)) * 1e6;
        if (err > worst) worst = err;
      }
    }
  }
  checks++; assert(n > 1900 && n < 2100, "about 2 s of data at 999.45 per second, got " + n);
  checks++; assert(worst < 3, "decoded strain within 3 microstrain of the demo input, worst " + worst);
  // a short on the excitation trips the fault after 100 ms
  board.shorted = true;
  for (let i = 0; i < 20; i++) { now += 0.02; board.tick(); }
  checks++; assert(texts.includes("ev exc_fault short"));
  eq(board.exc, false);
}

console.log(checks + " checks passed");

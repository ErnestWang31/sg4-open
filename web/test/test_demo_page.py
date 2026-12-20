"""
Headless test of web/sg4-logger.html in Demo mode (Playwright + Chromium).
Usage: python test_demo_page.py [screenshot path]
It loads the page from disk, starts the demo, and checks the plot, the
readouts, the wiring check, the CSV export, the 8 kSPS load and the fault
messages.
"""
import csv, io, math, os, sys, time
from playwright.sync_api import sync_playwright

HERE = os.path.dirname(os.path.abspath(__file__))
PAGE = "file://" + os.path.join(HERE, "..", "sg4-logger.html")
SHOT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "..", "sg4-logger-demo.png")
FMOD = 4093750.0
checks = 0

def ok(cond, msg):
    global checks
    checks += 1
    if not cond:
        raise AssertionError(msg)
    print("ok  ", msg)

def colored_pixels(page):
    # count canvas pixels that have a channel line colour (not grey)
    return page.evaluate("""() => {
        const c = document.getElementById('plot');
        const d = c.getContext('2d').getImageData(0, 0, c.width, c.height).data;
        let n = 0;
        for (let i = 0; i < d.length; i += 4) {
            const mx = Math.max(d[i], d[i+1], d[i+2]), mn = Math.min(d[i], d[i+1], d[i+2]);
            if (d[i+3] > 100 && mx - mn > 60) n++;
        }
        return n; }""")

def messages(page):
    return page.locator("#messages").inner_text()

def run_check(page):
    page.click("#btnCheck")
    page.wait_for_function("() => !document.getElementById('checkTable').hidden && !window.sg4.state.checkBusy", timeout=20000)
    return page.evaluate("() => window.sg4LastCheck")

def parse_csv(text):
    rows = list(csv.reader(io.StringIO(text)))
    return rows[0], rows[1:]

with sync_playwright() as p:
    browser = p.chromium.launch(executable_path=os.environ.get("SG4_CHROMIUM") or None)
    errors = []

    # ---------- main run: Blob download fallback ----------
    ctx = browser.new_context(viewport={"width": 1280, "height": 1150}, accept_downloads=True)
    ctx.add_init_script("delete window.showSaveFilePicker;")
    page = ctx.new_page()
    page.on("pageerror", lambda e: errors.append(str(e)))
    page.on("console", lambda m: errors.append(m.text) if m.type == "error" else None)
    page.goto(PAGE)
    ok("Not connected" in messages(page), "start: 'Not connected' message is shown")
    ok(page.locator("#btnRecord").is_disabled(), "start: Record is disabled")
    base = colored_pixels(page)
    ok(base < 400, "start: plot has no traces, only the legend (%d coloured pixels)" % base)

    page.click("#btnDemo")
    page.wait_for_timeout(3500)
    ok("Demo mode" in messages(page), "demo: demo message is shown")
    ok(page.evaluate("() => window.sg4.state.haveData"), "demo: data arrives through the decoder")
    exc = page.locator("#excVolt").inner_text()
    ok(exc.endswith(" V") and abs(float(exc[:-2]) - 2.497) < 0.01, "demo: measured bridge voltage shown (%s)" % exc)
    n_col = colored_pixels(page)
    ok(n_col > base + 2000, "demo: plot draws traces (%d coloured pixels)" % n_col)
    pp0 = float(page.locator("#pp0").inner_text())
    ok(300 < pp0 < 900, "demo: channel 1 peak to peak is plausible (%.1f microstrain)" % pp0)
    ok(page.locator("#unit0").inner_text() == "µε", "demo: unit is microstrain")

    # bridge types: 1 quarter, 2 half, 3 full, 4 mV/V only
    page.select_option("#type1", "half")
    page.select_option("#type2", "full")
    page.select_option("#ohms2", "350")
    page.select_option("#type3", "mvv")
    page.select_option("#ohms3", "350")
    page.wait_for_timeout(1500)
    page.click("#btnZeroAll")
    page.wait_for_timeout(300)
    tare = page.evaluate("() => window.sg4.state.tare")
    ok(all(abs(t) > 1e-6 for t in tare), "zero: tare ratios stored %s" % ["%.3e" % t for t in tare])
    ok(page.locator("#unit3").inner_text() == "mV/V", "channel 4 shows mV/V")

    rows = run_check(page)
    for r in rows:
        ok(r["ok"] and abs(r["diff"]) < 1.0,
           "wiring check ch%d: expected %.4f, measured %.4f mV/V, diff %+.2f %%" % (r["c"] + 1, r["expected"], r["measured"], r["diff"]))
    ok(abs(rows[0]["expected"] - (-0.29982)) < 1e-4 and abs(rows[2]["expected"] - (-0.87347)) < 1e-4,
       "wiring check: expected steps are -0.2998 (120 ohm) and -0.8735 (350 ohm) mV/V")
    ok(page.evaluate("() => (window.sg4.state.flags & 2) === 0"), "wiring check: shunt is off afterwards")

    # wrong gauge resistance setting must be flagged (demo gauge follows the
    # setting, so cheat: freeze the demo value at 120 and tell the page 350)
    page.evaluate("() => { const d = window.sg4.demo(); d._o = d.gaugeOhms; Object.defineProperty(d, 'gaugeOhms', {get(){ return [120,120,350,350]; }, set(v){}}); }")
    page.select_option("#ohms0", "350")
    rows = run_check(page)
    ok(not rows[0]["ok"] and rows[1]["ok"], "wiring check: wrong gauge ohms on ch1 is reported (diff %+.0f %%)" % rows[0]["diff"])
    page.select_option("#ohms0", "120")
    # a part that moves during the check must be reported, not judged
    page.evaluate("() => { window.sg4.demo().noHold = true; }")
    rows = run_check(page)
    ok(rows[0]["moved"] and not rows[0]["ok"], "wiring check: a moving reading is reported")
    page.evaluate("() => { window.sg4.demo().noHold = false; }")
    page.wait_for_timeout(1200)
    # end with a good check and a few seconds of live data for the screenshot
    rows = run_check(page)
    ok(all(r["ok"] for r in rows), "wiring check: all four channels good again")
    page.wait_for_timeout(8000)

    page.screenshot(path=SHOT, full_page=True)
    ok(os.path.getsize(SHOT) > 20000, "screenshot saved: " + SHOT)

    # ---------- record 2 s at 1 kSPS ----------
    page.click("#btnRecord")
    page.wait_for_timeout(2000)
    with page.expect_download() as dl:
        page.click("#btnRecord")
    path = dl.value.path()
    text = open(path, encoding="utf-8").read()
    header, data = parse_csv(text)
    print("     CSV header:", header)
    ok(header[0] == "time_s" and len(header) == 1 + 4 * 2 + 1, "csv: time, 2 columns per channel, excitation")
    ok("Channel 1 (microstrain)" in header and "Channel 4 (mV/V, zeroed)" in header and "Channel 1 raw (mV/V)" in header, "csv: column names")
    rate = FMOD / 4096
    ok(1700 < len(data) < 2400, "csv: %d rows in about 2 s at %.3f per second" % (len(data), rate))
    t = [float(r[0]) for r in data]
    ok(t[0] == 0.0 and max(abs(t[k] - k / rate) for k in range(len(t))) < 1e-6, "csv: time = n / exact rate (%.6f s step), no gaps" % (1 / rate))
    ue1 = [float(r[1]) for r in data]; raw1 = [float(r[2]) for r in data]
    ok(max(ue1) - min(ue1) > 100 and max(abs(v) for v in ue1) < 1200, "csv: ch1 microstrain plausible (%.1f .. %.1f)" % (min(ue1), max(ue1)))
    ok(max(abs(v) for v in raw1) < 2.0, "csv: ch1 raw mV/V plausible (%.4f .. %.4f)" % (min(raw1), max(raw1)))
    # the microstrain column must follow from the raw column by the quarter bridge equation
    worst = 0.0
    for u, r in zip(ue1, raw1):
        vr = r / 1000 - tare[0]
        worst = max(worst, abs(-4 * vr / (2.0 * (1 + 2 * vr)) * 1e6 - u))
    ok(worst < 0.02, "csv: ch1 microstrain = -4Vr/(GF(1+2Vr)) of raw minus tare (worst error %.4f)" % worst)
    # half bridge column (ch2) and mV/V column (ch4)
    worst = max(abs(-2 * (float(r[4]) / 1000 - tare[1]) / 2.0 * 1e6 - float(r[3])) for r in data)
    ok(worst < 0.02, "csv: ch2 microstrain = -2Vr/GF (worst error %.4f)" % worst)
    worst = max(abs((float(r[8]) - tare[3] * 1000) - float(r[7])) for r in data)
    ok(worst < 2e-6, "csv: ch4 zeroed mV/V = raw mV/V minus tare")
    ev = [float(r[9]) for r in data]
    ok(all(abs(v - 2.497) < 0.01 for v in ev), "csv: excitation column near 2.497 V")

    # ---------- 8 kSPS: page must keep up ----------
    page.select_option("#selRate", "512")
    page.wait_for_timeout(1000)
    a = page.evaluate("() => ({t: window.sg4.state.lastT, w: performance.now(), lost: window.sg4.state.lost})")
    frames0 = page.evaluate("() => { window.__f = 0; const f = () => { window.__f++; requestAnimationFrame(f); }; requestAnimationFrame(f); return 0; }")
    page.wait_for_timeout(4000)
    b = page.evaluate("() => ({t: window.sg4.state.lastT, w: performance.now(), lost: window.sg4.state.lost, f: window.__f, rate: window.sg4.state.rate})")
    ratio = (b["t"] - a["t"]) / ((b["w"] - a["w"]) / 1000)
    ok(abs(b["rate"] - FMOD / 512) < 1e-6, "8 kSPS: exact rate %.3f per second" % b["rate"])
    ok(0.9 < ratio < 1.1, "8 kSPS: data time keeps up with real time (ratio %.3f)" % ratio)
    ok(b["f"] > 40, "8 kSPS: page stays responsive (%d animation frames in 4 s)" % b["f"])
    ok(b["lost"] == 0, "8 kSPS: no lost samples")
    page.click("#btnRecord"); page.wait_for_timeout(1500)
    with page.expect_download() as dl:
        page.click("#btnRecord")
    header, data = parse_csv(open(dl.value.path(), encoding="utf-8").read())
    t = [float(r[0]) for r in data]
    rate8 = FMOD / 512
    ok(len(data) > 9000 and max(abs(t[k] - k / rate8) for k in range(len(t))) < 1e-6, "8 kSPS: full-rate CSV, %d rows, step %.6f s" % (len(data), 1 / rate8))
    page.select_option("#selRate", "4096")
    page.wait_for_timeout(800)

    # ---------- faults ----------
    ok("Samples were lost" not in messages(page), "no lost-sample message before the test")
    page.evaluate("() => { window.sg4.demo().dropNext = 2; }")
    page.wait_for_timeout(800)
    import re
    mm = re.search(r"Samples were lost: (\d+)", messages(page))
    ok(mm and 2 <= int(mm.group(1)) <= 32, "lost samples are found by the sequence counter and reported (%s)" % (mm.group(1) if mm else "none"))
    page.click("#messages button")
    page.wait_for_timeout(400)
    ok("Samples were lost" not in messages(page), "Clear removes the lost-sample message")

    page.evaluate("() => { window.sg4.demo().gains[1] = 128; window.sg4.demo().offset[1] = 0.02; }")
    page.wait_for_timeout(1600)
    ok("Channel 2: the input is out of range" in messages(page), "near full scale is reported per channel")
    page.evaluate("() => { window.sg4.demo().gains[1] = 32; window.sg4.demo().offset[1] = -0.00035; }")

    page.evaluate("() => { window.sg4.demo().shorted = true; }")
    page.wait_for_timeout(1800)
    ok("Excitation fault" in messages(page), "excitation short is reported")
    ok(page.locator("#excVolt").inner_text() == "off", "excitation shows off after the fault")
    page.evaluate("() => { window.sg4.demo().shorted = false; }")
    page.click("#btnExc")
    page.wait_for_timeout(1500)
    ok("Excitation fault" not in messages(page) and page.locator("#excVolt").inner_text().endswith(" V"), "excitation can be switched on again")

    page.click("#btnDemo")
    page.wait_for_timeout(300)
    ok("Not connected" in messages(page), "stop demo: back to 'Not connected'")
    ctx.close()

    # ---------- second run: File System Access streaming writer ----------
    ctx = browser.new_context(viewport={"width": 1280, "height": 1000})
    ctx.add_init_script("""
        window.__written = []; window.__closed = false;
        window.showSaveFilePicker = async (opts) => ({
            name: opts.suggestedName,
            createWritable: async () => ({
                write: async (s) => { window.__written.push(s); },
                close: async () => { window.__closed = true; }
            })
        });""")
    page = ctx.new_page()
    page.on("pageerror", lambda e: errors.append(str(e)))
    page.goto(PAGE)
    page.click("#btnDemo")
    page.wait_for_timeout(1500)
    page.click("#btnRecord")
    page.wait_for_timeout(2000)
    chunks_during = page.evaluate("() => window.__written.length")
    page.click("#btnRecord")
    page.wait_for_timeout(500)
    res = page.evaluate("() => ({n: window.__written.length, closed: window.__closed, text: window.__written.join('')})")
    ok(chunks_during >= 4, "streaming writer: data is written while recording (%d chunks)" % chunks_during)
    ok(res["closed"], "streaming writer: file is closed on Stop")
    header, data = parse_csv(res["text"])
    ok(header[0] == "time_s" and 1700 < len(data) < 2400, "streaming writer: %d rows" % len(data))
    ctx.close()

    # ---------- no Web Serial: plain message ----------
    ctx = browser.new_context()
    ctx.add_init_script("delete Navigator.prototype.serial;")
    page = ctx.new_page()
    page.goto(PAGE)
    page.click("#btnConnect")
    page.wait_for_timeout(200)
    ok("cannot use serial ports" in messages(page), "no Web Serial: plain message")
    ctx.close()

    browser.close()
    ok(not errors, "no JavaScript errors (%s)" % errors[:3])

print("%d checks passed" % checks)

#!/bin/sh
# Regenerate fab/ (Gerbers + drill zip, BOM, and CPL) using KiCad 10 (kicad-cli).
# Run from the repository root: sh hw/tools/make_fab.sh
set -e
K="${KICAD_CLI:-kicad-cli}"
PCB=hw/sg4.kicad_pcb
SCH=hw/sg4.kicad_sch
OUT=fab
G="$OUT/gerbers"

rm -rf "$G"
mkdir -p "$G"

"$K" pcb export gerbers \
  --layers F.Cu,In1.Cu,In2.Cu,B.Cu,F.Paste,B.Paste,F.SilkS,B.SilkS,F.Mask,B.Mask,Edge.Cuts \
  -o "$G/" "$PCB" >/dev/null

"$K" pcb export drill \
  --format excellon --excellon-separate-th --excellon-units mm \
  -o "$G/" "$PCB" >/dev/null

"$K" pcb export pos \
  --format csv --units mm --side both --exclude-dnp \
  -o "$OUT/pos_raw.csv" "$PCB" >/dev/null

"$K" sch export netlist \
  --format kicadxml \
  -o "$OUT/net_raw.xml" "$SCH" >/dev/null

python3 - "$OUT/net_raw.xml" "$OUT/pos_raw.csv" "$OUT/rotation_offsets.csv" "$OUT/BOM_sg4_revE.csv" "$OUT/CPL_sg4_revE.csv" <<'PY'
import collections, csv, re, sys, xml.etree.ElementTree as ET

net_path, pos_path, off_path, bom_path, cpl_path = sys.argv[1:6]
net = ET.parse(net_path).getroot()
off = {r[0]: int(r[1]) for r in csv.reader(open(off_path)) if r}
groups = collections.OrderedDict()
key = lambda r: (re.match(r"[A-Z]+", r).group(0), int(re.search(r"\d+", r).group(0)))

for c in sorted(net.iter("comp"), key=lambda c: key(c.get("ref"))):
    f = {x.get("name"): (x.text or "") for x in c.iter("field")}
    if c.get("ref").startswith("TP") or not f.get("LCSC", ""):
        continue
    k = (f["LCSC"], (c.findtext("footprint") or "").split(":")[-1], f.get("MPN", ""))
    groups.setdefault(k, []).append(c.get("ref"))

with open(bom_path, "w", newline="") as fh:
    w = csv.writer(fh)
    w.writerow(["Comment", "Designator", "Footprint", "LCSC Part #"])
    for (lcsc, fp, mpn), refs in groups.items():
        w.writerow([mpn or lcsc, ",".join(refs), fp, lcsc])

bom_refs = {r for v in groups.values() for r in v}
n = 0
with open(cpl_path, "w", newline="") as fh:
    w = csv.writer(fh)
    w.writerow(["Designator", "Mid X", "Mid Y", "Layer", "Rotation"])
    for r in csv.DictReader(open(pos_path)):
        if r["Ref"] not in bom_refs:
            continue
        rot = (float(r["Rot"]) + off.get(r["Ref"], 0)) % 360
        w.writerow([r["Ref"], f"{float(r['PosX']):.4f}mm", f"{float(r['PosY']):.4f}mm", r["Side"].capitalize(), f"{rot:g}"])
        n += 1

print(f"BOM lines: {len(groups)}, parts: {len(bom_refs)}, CPL rows: {n}")
PY

rm -f "$OUT/sg4-gerbers-revE.zip"
(cd "$G" && zip -q -r ../sg4-gerbers-revE.zip .)
rm -rf "$G" "$OUT/pos_raw.csv" "$OUT/net_raw.xml"

"""Copy symbol fields (MPN, Manufacturer, LCSC, Datasheet) from the schematic to the board footprints and refill zones.

Equivalent to the field part of "Update PCB from Schematic" (KiCad GUI); positions, nets and tracks are untouched.
Usage: "C:/Program Files/KiCad/10.0/bin/python.exe" tools/pcb/sync_fields.py <board.kicad_pcb> <root.kicad_sch> [--write]
"""
import csv
import os
import subprocess
import sys
import tempfile

import pcbnew

KCLI = r"C:\Program Files\KiCad\10.0\bin\kicad-cli.exe"
FIELDS = ("MPN", "Manufacturer", "LCSC", "Datasheet")
board_path, sch_path = sys.argv[1:3]
write = "--write" in sys.argv

tmp = os.path.join(tempfile.mkdtemp(), "bom.csv")
subprocess.run([KCLI, "sch", "export", "bom", "--fields", "Reference,Footprint," + ",".join(FIELDS),
                "--group-by", "", "-o", tmp, sch_path], check=True, capture_output=True)
sch = {r["Reference"]: r for r in csv.DictReader(open(tmp, encoding="utf-8"))}

b = pcbnew.LoadBoard(board_path)
changed = 0
for fp in b.GetFootprints():
    ref = fp.GetReference()
    if ref not in sch:
        continue
    s = sch[ref]
    lib_id = s["Footprint"]
    if lib_id and fp.GetFPID().GetUniStringLibId() != lib_id:
        print(f"{ref}: footprint id {fp.GetFPID().GetUniStringLibId()} -> {lib_id}")
        nick, name = lib_id.split(":", 1)
        fp.SetFPID(pcbnew.LIB_ID(nick, name))
        changed += 1
    for k in FIELDS:
        want = s.get(k, "")
        have = fp.GetFieldText(k) if fp.HasField(k) else None
        if not want and have is None:
            continue
        if have != want:
            if not fp.HasField(k):
                fp.SetField(k, want)
                fp.GetField(k).SetVisible(False)
                fp.GetField(k).SetLayer(pcbnew.B_Fab if fp.IsFlipped() else pcbnew.F_Fab)
            else:
                fp.SetField(k, want)
            changed += 1
print("field changes:", changed)
if write:
    filler = pcbnew.ZONE_FILLER(b)
    filler.Fill(b.Zones())
    pcbnew.SaveBoard(board_path, b)
    print("zones refilled, saved")

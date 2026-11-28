"""Replace the AE1 chip-antenna footprint with the land pattern of Johanson datasheet 2450AT18A0100002E Rev 2.0.

KiCad's RF_Antenna:Johanson_2450AT18x100 has 1.2 x 1.8 mm pads, 2.9 mm apart (1.7 mm inner gap), so copper
reaches under the antenna body. The current datasheet (p. 3, evaluation board) shows pads 0.8 x 1.6 mm with
2.6 mm inner and 4.2 mm outer distance, i.e. pad centres at +/-1.7 mm.

Steps (all through pcbnew, the board is re-saved by KiCad's own writer):
1. build BekantX:Johanson_2450AT18A0100_3.2x1.6mm from the KiCad footprint, pads/courtyard per datasheet;
2. swap AE1 on the board in place (same position, side, orientation, fields, schematic link, nets);
3. move the end of the feed track that ended in the old pad 1 centre to the new pad 1 centre.

Usage: "C:/Program Files/KiCad/10.0/bin/python.exe" tools/pcb/ae1_footprint.py Pcb_Controller/BekantX.kicad_pcb [--write]
"""
import os
import sys

import pcbnew

FP_NAME = "Johanson_2450AT18A0100_3.2x1.6mm"
PAD = (0.8, 1.6)      # mm, along x (antenna axis) x across
PAD_X = 1.7           # mm, pad centre distance from the body centre
KICAD_FP = r"C:\Program Files\KiCad\10.0\share\kicad\footprints\RF_Antenna.pretty"

board_path = sys.argv[1]
write = "--write" in sys.argv
lib = os.path.join(os.path.dirname(os.path.abspath(board_path)), "BekantX.pretty")
mm = pcbnew.FromMM

# 1. library footprint
fp = pcbnew.FootprintLoad(KICAD_FP, "Johanson_2450AT18x100")
fp.SetFPID(pcbnew.LIB_ID("BekantX", FP_NAME))
fp.SetLibDescription("Johanson 2450AT18A0100002E (legacy 2450AT18A100E) 2.4-2.5 GHz chip antenna, EIA 1206, "
                     "land pattern per datasheet Rev 2.0 p. 3: pads 0.8 x 1.6 mm, 2.6 mm inner / 4.2 mm outer, "
                     "pad 1 feed, pad 2 NC (must be soldered)")
fp.SetKeywords("antenna 2.4GHz Johanson")
for pad in fp.Pads():
    sign = -1 if pad.GetNumber() == "1" else 1
    pad.SetSize(pcbnew.VECTOR2I(mm(PAD[0]), mm(PAD[1])))
    pad.SetFPRelativePosition(pcbnew.VECTOR2I(mm(sign * PAD_X), 0))
    pad.SetRoundRectRadiusRatio(0.125)
print("library pads:", [(p.GetNumber(), pcbnew.ToMM(p.GetFPRelativePosition().x), pcbnew.ToMM(p.GetSize().x),
                         pcbnew.ToMM(p.GetSize().y)) for p in fp.Pads()])
if write:
    pcbnew.FootprintSave(lib, fp)

# 2. swap on the board
b = pcbnew.LoadBoard(board_path)
old = b.FindFootprintByReference("AE1")
old_p1 = old.FindPadByNumber("1").GetPosition()
nets = {p.GetNumber(): p.GetNet() for p in old.Pads()}

new = pcbnew.FootprintLoad(lib, FP_NAME) if write else fp  # dry run: use the in-memory footprint
b.Add(new)
if old.IsFlipped():
    new.Flip(new.GetPosition(), pcbnew.FLIP_DIRECTION_TOP_BOTTOM)
new.SetOrientation(old.GetOrientation())
new.SetPosition(old.GetPosition())
new.SetReference(old.GetReference())
new.SetValue(old.GetValue())
for f in old.GetFields():
    if f.GetName() in ("Reference", "Value", "Footprint"):
        continue
    new.SetField(f.GetName(), f.GetText())
    nf = new.GetField(f.GetName())
    nf.SetVisible(f.IsVisible())
    nf.SetLayer(f.GetLayer())
for fld in ("Reference", "Value"):
    o, n = old.GetField(fld), new.GetField(fld)
    n.SetPosition(o.GetPosition())
    n.SetLayer(o.GetLayer())
    n.SetVisible(o.IsVisible())
    n.SetTextAngle(o.GetTextAngle())
    n.SetTextSize(o.GetTextSize())
    n.SetTextThickness(o.GetTextThickness())
    n.SetMirrored(o.IsMirrored())
new.SetPath(old.GetPath())
new.SetAttributes(old.GetAttributes())
new.SetLocked(old.IsLocked())
for p in new.Pads():
    p.SetNet(nets[p.GetNumber()])
new_p1 = new.FindPadByNumber("1").GetPosition()
b.Remove(old)

# 3. feed track end
moved = 0
for t in b.GetTracks():
    if t.GetClass() != "PCB_TRACK" or t.GetNetCode() != new.FindPadByNumber("1").GetNetCode():
        continue
    for get, set_ in ((t.GetStart, t.SetStart), (t.GetEnd, t.SetEnd)):
        if get() == old_p1:
            set_(new_p1)
            moved += 1
print("AE1", "side", "B" if new.IsFlipped() else "F", "rot", new.GetOrientationDegrees(),
      "pad1", pcbnew.ToMM(old_p1.x), pcbnew.ToMM(old_p1.y), "->", pcbnew.ToMM(new_p1.x), pcbnew.ToMM(new_p1.y),
      "track ends moved:", moved)
for p in new.Pads():
    q = p.GetPosition()
    print("  pad", p.GetNumber(), p.GetNetname(), round(pcbnew.ToMM(q.x), 3), round(pcbnew.ToMM(q.y), 3),
          "size", pcbnew.ToMM(p.GetSize().x), pcbnew.ToMM(p.GetSize().y), "layer", p.GetLayerName())
if write:
    pcbnew.SaveBoard(board_path, b)
    print("saved", board_path)

"""Rev. B of the controller board: without the ESP32 part, 4 layers, J10 at the back edge (2026-12-19).

  "C:/Program Files/KiCad/10.0/bin/python.exe" tools/pcb/bekantx_rev_b.py <step> <in.kicad_pcb> <out.kicad_pcb>

One-off record of the conversion, one process per step (pcbnew proxies break after Remove()). Every file needs a copy
of Pcb_Controller/BekantX.kicad_pro next to it. Order, with the other tools in between:
  strip    Rev. A (git tag archive/with-esp32): ESP32 parts, all signal tracks and loose copper out, 4 layers
  place    nets from the new schematic, J10/TP14/TP15, input parts around J10, hand tracks of the power path
  usb      USB pair by hand
           hv_route.py --keep --dirs=F.Cu:H,B.Cu:V --against=10 --via-costs=30
           touchup_router.py --layers=FB --hv=F:H,B:V --hvesc=2.5 --plane-nets=+3V3,GND,VCC --rip
  pours    outer GND pours
           drop_dangling.py, chamfer_corners.py, manhattan.py --corners-only, chamfer_corners.py, manhattan.py --passes=3,
           chamfer_corners.py, manhattan.py --corners-only, drop_dangling.py, chamfer_corners.py
  corners  the last corners by hand (fixed coordinates: only valid for this routing result), old texts, title block
  silk     references and labels of the moved and new parts, GND stitching, 4-layer stackup
           teardrops.py, gnd_pour.py
  review   findings of the board review (2026-12-19, fixed coordinates), then
           chamfer_corners.py, teardrops.py and gnd_pour.py again
"""
import json, math, os, sys

import pcbnew

from bekantx_finish import STACKUP, stitch
from bekantx_layout import P, ROOT, Part, add_rule_area, add_track, add_via, add_zone, load_netlist, unP
from bekantx_silk import Side, add_text, box, place_text, text_rect_fn

F, B = pcbnew.F_Cu, pcbnew.B_Cu
mm = pcbnew.ToMM
IFACE = ROOT / "CAD" / "board_interface.json"

GONE = set("AE1 C1 C10 C11 C12 C13 C14 C2 C29 C3 C4 C42 C5 C50 C51 C52 C6 C7 C8 C9 D1 L1 L2 R1 R2 R3 R33 R4 R43 R5 R6 R7 "
           "R8 SW1 SW2 SW9 TP14 TP15 TP16 U2 U3 U8 Y1 J10".split())
MOVED = ("J10", "D6", "F1", "C28", "D7", "R20", "R21", "R37")
# nets whose hand-made copper on the back stays
KEEP = {"GND", "+3V3", "VCC", "+12V", "Net-(U9-SW)", "Net-(U9-CB)", "Net-(U9-~{SHDN})", "Net-(D20-K)", "Net-(U20-CB)",
        "U9_FB", "Net-(D70-K)", "LINBUS", "VBUS", "Net-(J1-D+-PadA6)", "Net-(J1-D--PadA7)"}
PLANES = {"GND", "+3V3", "VCC"}


def seg_dist(p, a, e):
    dx, dy = e[0] - a[0], e[1] - a[1]
    n = dx * dx + dy * dy
    u = 0 if n == 0 else max(0, min(1, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / n))
    return math.hypot(p[0] - a[0] - u * dx, p[1] - a[1] - u * dy)


def strip(b):
    """Returns the items to remove. Decides on plain Python copies, removal comes last."""
    items, pads, dead = [], [], []
    for f in b.GetFootprints():
        r = f.GetReference()
        if r in GONE:
            items.append(f)
        for p in f.Pads():
            (dead if r in GONE or r in MOVED else pads).append(
                (p.GetNetname(), p.GetEffectiveShape(p.GetPrincipalLayer()), p.HasHole(), f.IsFlipped()))
    tracks = []
    for t in b.GetTracks():
        n, via, lay = t.GetNetname(), t.GetClass() == "PCB_VIA", t.GetLayer()
        ok = n in KEEP and (via or lay == B or (n in ("GND", "+3V3") and lay == F))
        ok = ok and (via or t.GetLength() > pcbnew.FromMM(0.02))
        a, e = t.GetStart(), t.GetEnd()
        tracks.append(dict(o=t, n=n, via=via, lay=lay, a=(mm(a.x), mm(a.y)), e=(mm(e.x), mm(e.y)), ok=ok))

    def in_pad(group, t, p):
        v = pcbnew.VECTOR2I(pcbnew.FromMM(p[0]), pcbnew.FromMM(p[1]))
        return any(q[0] == t["n"] and (t["via"] or q[2] or q[3] == (t["lay"] == B))
                   and q[1].Collide(v, pcbnew.FromMM(0.02)) for q in group)

    for t in tracks:                           # copper that led to a removed or moved part
        if t["ok"] and (in_pad(dead, t, t["a"]) or in_pad(dead, t, t["e"])) \
                and not (in_pad(pads, t, t["a"]) and in_pad(pads, t, t["e"])):
            t["ok"] = False
    changed = True
    while changed:                             # loose ends, one layer after the other
        changed = False
        for t in tracks:
            if not t["ok"]:
                continue
            same = [u for u in tracks if u is not t and u["ok"] and u["n"] == t["n"]
                    and (u["via"] or t["via"] or u["lay"] == t["lay"])]
            if t["via"]:
                touch = [u for u in same if not u["via"] and seg_dist(t["a"], u["a"], u["e"]) < 0.05]
                good = in_pad(pads, t, t["a"]) or bool(touch)
                if t["n"] not in PLANES:
                    good = good and (in_pad(pads, t, t["a"]) or len({u["lay"] for u in touch}) > 1)
            else:
                good = all(in_pad(pads, t, p) or any(
                    (u["via"] and math.dist(u["a"], p) < 0.3) or (not u["via"] and seg_dist(p, u["a"], u["e"]) < 0.05)
                    for u in same) for p in (t["a"], t["e"]))
            if not good:
                t["ok"] = False
                changed = True
    items += [t["o"] for t in tracks if not t["ok"]]
    for z in b.Zones():
        name = z.GetZoneName()
        if z.GetAssignedPriority() >= 30000 or "antenna" in name or name[:7] in ("GND top", "GND bot"):
            items.append(z)
        elif name in ("GND plane", "GND plane only"):
            z.SetLayer(pcbnew.In2_Cu)
    return items


def four_layers(b):
    b.SetCopperLayerCount(4)
    b.SetLayerName(pcbnew.In2_Cu, "In2.GND")
    b.SetLayerType(pcbnew.In2_Cu, pcbnew.LT_POWER)


def place(b):
    comps, nets = load_netlist()
    have = {str(k) for k in b.GetNetsByName()}
    for n in nets:
        if n not in have:
            b.Add(pcbnew.NETINFO_ITEM(b, n))
    fps = {f.GetReference(): f for f in b.GetFootprints()}
    for r, f in fps.items():
        for p in f.Pads() if r in comps else ():
            want = comps[r]["pads"].get(p.GetNumber())
            if want and p.GetNetname() != want[0]:
                print("net", r, p.GetNumber(), p.GetNetname(), "->", want[0])
                p.SetNet(b.FindNet(want[0]))
    for r in sorted(set(comps) - set(fps)):
        print("new", r)
        fps[r] = Part(b, r, comps[r]).fp

    def pads(r):
        return {p.GetNumber(): unP(p.GetPosition()) for p in fps[r].Pads()}

    def put(r, x, y, test=lambda q: True, pin=None):
        f = fps[r]
        if not f.IsFlipped():
            f.Flip(f.GetPosition(), pcbnew.FLIP_DIRECTION_LEFT_RIGHT)
        for rot in (0, 90, 180, 270):
            f.SetOrientationDegrees(rot)
            f.SetPosition(P(x, y))
            q = pads(r)
            if pin:                            # x, y is the position of this pin
                f.SetPosition(P(2 * x - q[pin][0], 2 * y - q[pin][1]))
                q = pads(r)
            if test(q):
                return
        raise SystemExit(f"{r}: no rotation fits")

    def row(q, left, right):                   # two pads in a horizontal row, `left` at the smaller x
        return abs(q[left][1] - q[right][1]) < 0.05 and q[left][0] < q[right][0]

    put("J10", 74.0, 31.75, lambda q: row(q, "3", "1"), "1")
    put("F1", 75.4, 27.6, lambda q: row(q, "1", "2"))
    put("C28", 71.3, 27.6, lambda q: row(q, "2", "1"))
    put("D7", 69.7, 25.0, lambda q: row(q, "2", "1"))
    put("D6", 83.0, 25.1, lambda q: row(q, "2", "1"))
    put("R20", 78.5, 30.0, lambda q: row(q, "1", "2"))
    put("R21", 79.25, 33.0, lambda q: row(q, "1", "2"))
    put("R37", 72.5, 22.4, lambda q: row(q, "1", "2"))
    put("TP14", 50.8, 31.0)
    put("TP15", 50.8, 28.2)

    def pd(r, n):
        return pads(r)[str(n)]

    def tr(net, pts, w, lay=B):
        add_track(b, net, pts, w, lay)

    def via(net, x, y, big=False):
        add_via(b, net, (x, y), *((0.8, 0.4) if big else ()))

    j1, j3 = pd("J10", 1), pd("J10", 3)
    tr("VDESK", [j1, (j1[0], pd("F1", 1)[1])], 0.8)
    tr("VDESK", [pd("F1", 1), pd("C28", 1)], 0.8)
    g = pd("C28", 2)
    tr("GND", [g, (g[0], 29.1)], 0.5); via("GND", g[0], 29.1)
    d = pd("D7", 2)                            # LIN: J10, then the ESD diode, then the transceiver
    tr("LINBUS", [j3, (j3[0], 31.0), (d[0], 31.0 - (j3[0] - d[0])), d], 0.3)
    tr("LINBUS", [d, (d[0], 24.0), (67.7, 24.0 - (d[0] - 67.7)), (67.7, 13.75)], 0.3)
    g = pd("D7", 1)
    tr("GND", [g, (g[0] + 1.4, g[1])], 0.5); via("GND", g[0] + 1.4, g[1])
    f, d = pd("F1", 2), pd("D6", 2)            # VIN: fuse, TVS, then on F.Cu to the diode D4
    tr("VIN", [f, (f[0] + 0.8, f[1]), (f[0] + 0.8 + f[1] - d[1], d[1]), d], 0.8)
    tr("VIN", [d, (d[0], 22.9)], 0.8); via("VIN", d[0], 22.9, True)
    g = pd("D6", 1)
    tr("GND", [g, (g[0], 27.3)], 0.8); via("GND", g[0], 27.3, True)
    tr("GND", [g, (g[0] + 2.2, g[1])], 0.8); via("GND", g[0] + 2.2, g[1], True)
    tr("VIN", [(d[0], 22.9), (99.15, 22.9), (99.65, 22.4), (99.65, 16.0)], 0.5, F); via("VIN", 99.65, 16.0, True)
    tr("VIN", [(99.65, 16.0), pd("D4", 2)], 0.5)
    c = pd("C40", 1)
    for x in (c[0] + 2.6, c[0] + 4.2):
        tr("VCC", [c, (x, c[1])], 0.8); via("VCC", x, c[1], True)
    tr("VCC", [pd("R20", 2), (80.525, 30.0)], 0.5)
    s, p4 = pd("R20", 1), pd("U20", 4)
    tr("Net-(U20-~{SHDN})", [s, (s[0], 31.0), (s[0] + 0.6, 31.6), (p4[0] - 0.662, 31.6), p4], 0.2)
    a, r, p3 = pd("R21", 2), pd("R22", 1), pd("U20", 3)
    tr("U20_FB", [a, r], 0.2)
    tr("U20_FB", [r, (p3[0] - 0.5 - (r[1] - p3[1]), r[1]), (p3[0] - 0.5, p3[1]), p3], 0.2)
    q = pd("R37", 2)
    tr("+3V3", [q, (q[0] + 1.35, q[1])], 0.3); via("+3V3", q[0] + 1.35, q[1])


def usb(b):
    """D+/D- in parallel on F.Cu from U4 to U1; the +3V3 stub at U4 belonged to a removed part."""
    def tr(net, pts, w, lay):
        add_track(b, net, pts, w, lay)
    dead = [t for t in b.GetTracks() if t.GetNetname() == "+3V3"
            and all(117.5 < q[0] < 119 and 26 < q[1] < 28.5 for q in (unP(t.GetStart()), unP(t.GetEnd())))]
    for net, pts in (("USB_D_N", [(57.25, 25.062), (57.25, 23.75)]), ("USB_D_P", [(57.75, 25.062), (57.75, 24.3)])):
        tr(net, pts, 0.2, B); add_via(b, net, pts[1], 0.5, 0.3)
    tr("USB_D_N", [(57.25, 23.75), (118.6, 23.75), (119.0, 24.15), (119.0, 25.05)], 0.25, F)
    tr("USB_D_P", [(57.75, 24.3), (117.9, 24.3), (118.35, 24.75), (118.35, 26.5), (118.8, 26.95), (119.162, 26.95)], 0.25, F)
    for net, v, pad in (("USB_D_N", (119.0, 25.05), (120.162, 25.05)), ("USB_D_P", (119.162, 26.95), (120.162, 26.95))):
        add_via(b, net, v, 0.5, 0.3); tr(net, [v, pad], 0.25, B)
    return dead


def outline():
    return [tuple(q) for q in json.loads(IFACE.read_text(encoding="utf-8"))["board"]["outline"]]


def pours(b):
    for name, lay in (("GND top", F), ("GND bottom", B)):
        add_zone(b, "GND", lay, outline(), name)
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())


def near(p, q):
    return abs(p[0] - q[0]) < 0.004 and abs(p[1] - q[1]) < 0.004


def corners(b):
    dead = []

    def ends(t):
        return unP(t.GetStart()), unP(t.GetEnd())

    def tracks(net):
        return [t for t in b.GetTracks() if t.GetClass() == "PCB_TRACK" and t.GetNetname() == net]

    def move(net, frm, to, other=None):        # end point frm -> to (only the segment whose other end is `other`)
        n = 0
        for t in tracks(net):
            a, e = ends(t)
            if near(a, frm) and (other is None or near(e, other)):
                t.SetStart(P(*to)); n += 1
            elif near(e, frm) and (other is None or near(a, other)):
                t.SetEnd(P(*to)); n += 1
        if not n:
            raise SystemExit(f"{net}: nothing ends at {frm}; another routing result?")

    def drop(net, p, q):
        hit = [t for t in tracks(net) if (near(ends(t)[0], p) and near(ends(t)[1], q))
               or (near(ends(t)[0], q) and near(ends(t)[1], p))]
        if len(hit) != 1:
            raise SystemExit(f"{net}: {len(hit)} segments {p}-{q}")
        dead.extend(hit)

    move("HMI_I2C_SCL", (60.309, 30.585), (60.58, 30.585))
    move("BTN_4", (59.708, 20.277), (59.708, 20.58))
    move("+12V", (76.386, 33.014), (76.372, 33.0))
    move("+12V", (77.173, 33.014), (77.173, 33.0))
    move("+12V", (77.173, 33.0), (77.173, 33.0))          # T junctions: the same point to the nanometre
    move("+12V", (60.139, 18.851), (60.139, 18.851))
    drop("GND", (44.088, 15.462), (44.044, 15.506))       # small loops at R46 and TP21
    drop("GND", (44.044, 15.506), (44.0, 15.462))
    drop("GND", (44.0, 15.462), (44.0, 15.05))
    move("GND", (44.088, 15.462), (44.088, 14.962), (44.088, 14.25))
    add_track(b, "GND", [(44.088, 14.962), (44.0, 15.05)], 0.2, B, locked=False)
    for p, q in (((83.662, 16.062), (83.706, 16.106)), ((83.706, 16.106), (83.75, 16.062)), ((83.75, 16.062), (83.75, 15.25))):
        drop("BTN_4_SW", p, q)
    move("BTN_4_SW", (83.662, 16.062), (83.662, 15.25), (83.662, 15.987))
    dead += [t for t in b.GetTracks() if t.GetClass() == "PCB_TRACK" and t.GetLength() < 2000 and t not in dead]
    old = ("RST", "VSPI", "USB SEL", "BOOT", "LIN", "GND", "VDESK")
    new = {"BEKANT controller r1": "BEKANT controller rev B", "BekantX r1": "BekantX rev B"}
    for d in b.GetDrawings():
        if d.GetClass() == "PCB_TEXT":
            if d.GetText() in old:
                dead.append(d)
            elif d.GetText() in new:
                d.SetText(new[d.GetText()])
    tb = b.GetTitleBlock()
    tb.SetTitle("BekantX desk controller"); tb.SetRevision("B"); tb.SetDate("2026-12-19")
    tb.SetComment(0, "Single controller STM32G0B1, desk control only, 4 layers")
    if "GND plane only" not in [z.GetZoneName() for z in b.Zones()]:
        add_rule_area(b, outline(), "GND plane only", [pcbnew.In2_Cu], tracks=True, vias=False, pour=False)
    return dead


def silk(b):
    fps = {f.GetReference(): f for f in b.GetFootprints()}
    redo = MOVED[1:] + ("C25", "R32", "R24")
    txt = {d.GetText(): d for d in b.GetDrawings() if d.GetClass() == "PCB_TEXT"}
    for r in redo:
        fps[r].Reference().SetLayer(pcbnew.B_Fab)
    labels = (("DESK", "J10"), ("TXD", "TP14"), ("RXD", "TP15"))
    name = txt["BekantX rev B"]
    for t in [txt[k] for k, _ in labels] + [name]:
        t.SetPosition(P(300, 300))             # out of the way while the obstacles are collected
    front, back = Side(b, False), Side(b, True)
    for s in (front, back):
        for d in b.GetDrawings():
            if d.GetLayer() == s.silk and d.GetClass() == "PCB_TEXT" and unP(d.GetPosition())[0] < 150:
                s.labels.append(box(d))
        for r, f in fps.items():
            if r not in redo and f.Reference().IsVisible() and f.Reference().GetLayer() == s.silk:
                s.labels.append(box(f.Reference()))

    def own(r):
        return next((c for c in back.courts if c[0] == r), (r, box(fps[r])))

    for k, r in labels:
        if not place_text(back, txt[k], own(r), text_rect_fn(b, txt[k])):
            print("no room for the label", k)
    for r in redo:
        t = fps[r].Reference()
        t.SetLayer(pcbnew.B_SilkS); t.SetMirrored(True); t.SetVisible(True)
        t.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_CENTER); t.SetVertJustify(pcbnew.GR_TEXT_V_ALIGN_CENTER)
        if not place_text(back, t, own(r), text_rect_fn(b, t)):
            print("no room for the reference", r)
    name.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_CENTER)
    name.SetTextSize(P(1.2 - 100, 1.2 - 80)); name.SetTextThickness(pcbnew.FromMM(0.2)); name.SetPosition(P(36, 31.0))
    add_text(b, "J10: 1 VDESK  2 GND  3 LIN", 33.0, 34.5, 1.0, back=True, justify=pcbnew.GR_TEXT_H_ALIGN_CENTER)
    for p in fps["J10"].Pads():                # pin names on the solder side of J10
        x, y = unP(p.GetPosition())
        t = add_text(b, {"1": "VDESK", "2": "GND", "3": "LIN"}[p.GetNumber()], x, y - 1.6, 1.0)
        t.SetTextAngleDegrees(90)
    print("stitching vias:", stitch(b, json.loads(IFACE.read_text(encoding="utf-8"))))
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())      # before saving: free vias on an old fill would change their net


def review(b):
    """Findings of the board review: unbroken +3V3 plane under the USB pair, more GND vias, labels, double segments."""
    nm = pcbnew.FromMM
    z = next(z for z in b.Zones() if z.GetZoneName() == "VCC area")
    o = z.Outline()                            # in place: SetOutline() with an own SHAPE_POLY_SET crashes
    o.RemoveAllContours()
    o.NewOutline()
    for p in ((84.0, 7.0), (96.4, 7.0), (96.4, 10.4), (98.6, 10.4), (98.6, 7.0), (121.0, 7.0), (121.0, 22.8),
              (108.5, 22.8), (108.5, 21.0), (104.6, 21.0), (104.6, 22.8), (84.0, 22.8)):
        o.Append(P(*p))
    dead, gone_vias = [], ((82.324, 28.75), (80.525, 30.05), (92.0, 26.35))
    for t in b.GetTracks():
        if t.GetNetname() != "VCC":
            continue
        a, e = unP(t.GetStart()), unP(t.GetEnd())
        if t.GetClass() == "PCB_VIA":
            if any(near(a, v) for v in gone_vias):
                dead.append(t)
        elif 91.9 < a[0] < 93.2 and 91.9 < e[0] < 93.2 and min(a[1], e[1]) > 25.2:
            dead.append(t)                     # stub from R40 to the old via
    if len(dead) != 7:
        raise SystemExit(f"VCC: {len(dead)} items found instead of 7; another routing result?")
    # U20 and R40 get their VCC by a track across the USB corridor instead of the plane
    add_via(b, "VCC", (88.4, 19.95))
    add_track(b, "VCC", [(88.4, 19.95), (88.4, 27.6), (87.5, 28.5), (82.574, 28.5), (82.324, 28.75)], 0.5, B, locked=False)
    add_via(b, "VCC", (93.088, 20.95))
    add_track(b, "VCC", [(93.088, 20.95), (93.088, 25.25)], 0.5, B, locked=False)
    add_via(b, "GND", (87.35, 26.1), 0.8, 0.4)  # TVS D6
    add_track(b, "GND", [(87.35, 25.1), (87.35, 26.1)], 0.8, B, locked=False)
    add_via(b, "GND", (86.25, 27.3), 0.8, 0.4)
    add_track(b, "GND", [(85.15, 27.3), (86.25, 27.3)], 0.8, B, locked=False)

    def free(x, y, r=0.3):
        v = P(x, y)
        for f in b.GetFootprints():
            for p in f.Pads():
                gap = 0.1 if p.GetNetname() == "GND" else 0.3
                if any(p.IsOnLayer(la) and p.GetEffectiveShape(la).Collide(v, nm(r + gap)) for la in (F, B)):
                    return False
        for t in b.GetTracks():
            via = t.GetClass() == "PCB_VIA"
            if via and math.dist(unP(t.GetStart()), (x, y)) < 0.65:
                return False
            if t.GetNetname() != "GND" and t.GetEffectiveShape(t.GetLayer()).Collide(v, nm(r + 0.3)):
                return False
        return True

    fps = {f.GetReference(): f for f in b.GetFootprints()}
    for ref in ("D20", "C17", "C18"):          # one more GND via next to the pad, straight out of it
        pad = next(p for p in fps[ref].Pads() if p.GetNetname() == "GND")
        (x, y), s = unP(pad.GetPosition()), pad.GetBoundingBox().GetSize()
        hx, hy = mm(s.x) / 2 + 0.42, mm(s.y) / 2 + 0.42
        spots = [(x + sx * hx, y + d) for sx in (1, -1) for d in (0, 0.4, -0.4)] + \
                [(x + d, y + sy * hy) for sy in (1, -1) for d in (0, 0.5, -0.5)]
        for q in spots:
            if 0.8 < q[1] < 37.2 and free(*q):
                add_via(b, "GND", q)
                add_track(b, "GND", [(x, q[1]) if abs(abs(q[0] - x) - hx) < 1e-6 else (q[0], y), q], 0.5, B, locked=False)
                print("GND via", ref, [round(v, 2) for v in q])
                break
        else:
            print("no room for a GND via at", ref)

    def key(t):                                # == compares the content of tracks, copies would count as the same
        return t.m_Uuid.AsString()

    gone = {key(t) for t in dead}
    tr = [t for t in b.GetTracks() if t.GetClass() == "PCB_TRACK" and key(t) not in gone]
    for i, t in enumerate(tr):                 # segments that lie completely on another one of the same net
        a, e = unP(t.GetStart()), unP(t.GetEnd())
        for j, u in enumerate(tr):
            if i == j or key(u) in gone or u.GetNetname() != t.GetNetname() or u.GetLayer() != t.GetLayer() \
                    or u.GetWidth() < t.GetWidth():
                continue
            c, d = unP(u.GetStart()), unP(u.GetEnd())
            if seg_dist(a, c, d) < 0.001 and seg_dist(e, c, d) < 0.001:
                dead.append(t)
                gone.add(key(t))
                break
    for t in tr:                               # knot of 0.06 mm pieces beside R18: one 45 degree step instead
        ends = (unP(t.GetStart()), unP(t.GetEnd()))
        if t.GetNetname() != "BTN_2" or key(t) in gone:
            continue
        if any(near(q, (32.162, 17.706)) for q in ends):
            dead.append(t)
        elif near(ends[0], (33.838, 17.75)) and near(ends[1], (31.994, 17.75)):
            t.SetEnd(P(32.206, 17.75))
            add_track(b, "BTN_2", [(32.206, 17.75), (32.118, 17.662)], mm(t.GetWidth()), B, locked=False)
    txt = {d.GetText(): d for d in b.GetDrawings() if d.GetClass() == "PCB_TEXT"}
    txt["TXD"].SetPosition(P(50.8, 32.5))      # below TP14, SDA below TP18
    txt["SDA"].SetPosition(P(50.0, 36.6))
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())
    return dead


def stackup(path):
    t = open(path, encoding="utf-8").read()
    i = t.index("\t\t(stackup")
    j = t.index("\n\t\t)", i) + 4
    open(path, "w", encoding="utf-8", newline="\n").write(t[:i] + STACKUP.rstrip("\n") + t[j:])


STEPS = {"strip": strip, "place": place, "usb": usb, "pours": pours, "corners": corners, "silk": silk, "review": review}

if __name__ == "__main__":
    step, src, dst = sys.argv[1:4]
    board = pcbnew.LoadBoard(src)
    dead_items = STEPS[step](board) or []
    if step in ("place", "usb"):               # the autorouter must not touch the hand-made copper
        for tr_ in board.GetTracks():
            tr_.SetLocked(True)
    for it in dead_items:
        board.Remove(it)
    if step == "strip":
        four_layers(board)
    pcbnew.SaveBoard(dst, board)
    if step == "silk":
        stackup(dst)
    print(f"{step}: {len(dead_items)} items removed, saved {dst}")
    sys.stdout.flush()
    os._exit(0)                                # skips the slow and noisy pcbnew teardown

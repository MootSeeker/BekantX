"""Drawing sheet of the assembly (BX-ENC-100, sheet 1): section through the stack, plan, isometric, parts list."""
from __future__ import annotations

import math

from build123d import Compound

from drawing_common import (  # noqa: F401
    CA, E, HW, P, SA, X, Y, Y_MAX, Z, Z_MAX, Sheet, View, cut_away, fmt, sheet_fields)


def balloon(sh: Sheet, v: View, feature, centre_paper, num: str):
    """Position number in a circle with a leader to the feature."""
    f = v.P(feature)
    cx, cy = centre_paper
    r = 3.6
    d = math.hypot(f[0] - cx, f[1] - cy)
    start = (cx + (f[0] - cx) / d * r, cy + (f[1] - cy) / d * r)
    sh.line([start, f], "thin")
    v._arrow(f, ((f[0] - cx) / d, (f[1] - cy) / d), length=2.0, half=0.4)
    sh.circle((cx, cy), r, "thin")
    sh.text(cx, cy - 1.3, num, 3.6, "middle", bold=True)


def isometric(sh: Sheet, shape, paper, scale):
    """Isometric-like view from the front, the +X side and below the front edge."""
    w = (0.52, -0.46, -0.72)
    n = math.sqrt(sum(c * c for c in w))
    w = tuple(c / n for c in w)
    up0 = (0.0, 1.0, 0.0)
    dot = sum(a * b for a, b in zip(up0, w))
    u = tuple(a - dot * b for a, b in zip(up0, w))
    nu = math.sqrt(sum(c * c for c in u))
    u = tuple(c / nu for c in u)
    r = (u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0])
    v = View(sh, r, u, paper=(0, 0), scale=scale)
    bb = shape.bounding_box()
    pts = [v.L((x, y, z)) for x in (bb.min.X, bb.max.X) for y in (bb.min.Y, bb.max.Y) for z in (bb.min.Z, bb.max.Z)]
    uc = (min(p[0] for p in pts) + max(p[0] for p in pts)) / 2
    vc = (min(p[1] for p in pts) + max(p[1] for p in pts)) / 2
    v.paper = (paper[0] - scale * uc, paper[1] - scale * vc)
    v.project(shape)
    return v


def sheet_assembly(parts) -> Sheet:
    case, lid, keypad, env = parts["case"], parts["lid"], parts["keypad"], parts["env"]
    sh = Sheet("assembly")
    sh.frame(sheet_fields("Zusammenbau", "BekantX-Gehäuse r4 mit Platine (Zeichnungssatz)", "BX-ENC-100", 1,
                          "siehe Stückliste", "2:1 / 5:1 / 1:2"))
    LZ, LT, T, H = E.LEDGE_Z, E.LEDGE_T, P.arm_thickness, P.block_height

    # ---- section A-A (x = 11, through the button M4): stack of front plate, switch, board, parts, lid
    xa = P.button_x[2]
    names = {"case": case, "lid": lid, "keypad": keypad, "pcb": env["pcb"], "back": env["back_components"],
             "switch": env["switches"], "oled": env["oled"], "usb": env["usb"]}
    halves = {k: cut_away(v, 0, xa, True) for k, v in names.items()}
    halves = {k: h for k, h in halves.items() if h is not None and h.volume > 1e-6}
    allh = Compound(children=list(halves.values()))
    oxa, oya = 48.0, 172.0
    va = View(sh, Y, Z, paper=(oxa, oya), scale=2.0)
    va.project(allh)
    for key, kind in (("case", "a"), ("lid", "b"), ("keypad", "c"), ("pcb", "d")):
        va.section_faces(halves[key], 0, xa, kind)
    va.dim((xa, 0, 0), (xa, 0, H), 10)
    va.dim((xa, 0, 0), (xa, P.block_depth, 0), -22)
    va.dim((xa, 0, 0), (xa, Y_MAX, 0), -30, e2=(xa,) + E.arm_yz(P.arm_length, 0))
    va.dim((xa, Y_MAX, 0), (xa, Y_MAX, Z_MAX), -22, e1=(xa, P.block_depth, 0),
           e2=(xa,) + E.arm_yz(P.arm_length, T))
    # balloons
    balloon(sh, va, (xa,) + E.arm_yz(42.0, 1.0), (va.P((xa,) + E.arm_yz(42.0, 1.0))[0] + 22, va.P((xa,) + E.arm_yz(42.0, 1.0))[1] - 10), "1")
    balloon(sh, va, (xa, 40.0, 18.3), va.P((xa, 40.0, 30.0)), "2")
    balloon(sh, va, (xa, P.ui_y, -0.6), va.P((xa, 10.0, -6.0)), "3")
    balloon(sh, va, (xa, 20.0, P.pcb_top_z + P.pcb_t / 2), va.P((xa, 20.0, 24.5)), "4")
    va.title(oxa, oya - 42, f"Schnitt A–A (x = {fmt(xa)}, durch die Taste M4)", "M 2:1")

    # ---- plan (outside of the lid) and isometric view, 1:2
    solids = Compound(children=[case, lid, keypad])
    ox_p, oy_p = 286.0, 238.0
    vp = View(sh, X, Y, paper=(ox_p, oy_p), scale=0.5)
    vp.project(solids)
    vp.cut_line((xa, -6), (xa, Y_MAX + 8), "A", (-1, 0), arm=6.0, seg=5.0)
    vp.title(ox_p - 35, oy_p - 12, "Draufsicht Deckelseite", "M 1:2", h=3.2)
    vi = isometric(sh, solids, (358.0, 258.0), 0.5)
    sh.text(330, oy_p - 12, "Ansicht schräg", 3.2, "start", bold=True)
    sh.text(330 + 33, oy_p - 12, "M 1:2", 2.6, "start")
    sh.text(330, oy_p - 17, f"Hauptmasse {fmt(P.width)} × {fmt(Y_MAX)} × {fmt(Z_MAX)}", 2.5, "start")

    # ---- details: snap (x = -34) and hinge (x = -22), case and lid together
    notes_d = {"D": [f"Lippe/Nase: Überdeckung {fmt(E.SNAP_P - E.C_RHO)}, Spiel Nase–Lippe {fmt(P.snap_gap)},",
                     f"Spiel Deckel–Rand {fmt(P.lid_clearance)}"],
               "E": [f"Zunge {fmt(P.hinge_t)} dick in Tasche {fmt(P.hinge_t + P.hinge_clearance)},",
                     f"Spitzenspiel {fmt(P.hinge_tip_gap)}"]}
    for letter, xs, centre, pc, note in (
            ("D", -34.0, (3.0, 17.0), (262, 168), "Schnapp-Lippe"),
            ("E", -22.0, E.arm_yz(E.S_END_WALL + 1, E.LEDGE_T + 0.6), (350, 168), "Scharnier")):
        hl = {k: cut_away(v, 0, xs, True) for k, v in (("case", case), ("lid", lid))}
        comp = Compound(children=list(hl.values()))
        uc, vc = centre
        hs = 6.0
        clip = (uc - hs, vc - hs, uc + hs, vc + hs)
        dv = View(sh, Y, Z, paper=(pc[0] - 5 * uc, pc[1] - 5 * vc), scale=5.0)
        dv.project(comp, clip=clip)
        dv.section_faces(hl["case"], 0, xs, "a", clip=clip)
        dv.section_faces(hl["lid"], 0, xs, "b", clip=clip)
        dv.frame_rect(clip)
        x0, y0 = dv.P((clip[0], clip[1]))
        sh.text(x0, y0 - 6.5, f"Detail {letter}", 4.0, "start", bold=True)
        sh.text(x0 + 24, y0 - 6.5, f"{note} (x = {fmt(xs)}, M 5:1)", 3.2, "start")
        for i, ln in enumerate(notes_d[letter]):
            sh.text(x0, y0 - 11.5 - 4.0 * i, ln, 2.5, "start")
    # ---- parts list and stack heights
    rows = [
        ["Pos.", "Anz.", "Benennung", "Bemerkung", "Zeichnung"],
        ["1", "1", "Gehäuse (Case r4)", "gedruckt, PLA / PETG", "BX-ENC-110, -111"],
        ["2", "1", "Deckel (Lid r4)", "gedruckt, PLA / PETG", "BX-ENC-120"],
        ["3", "1", "Tastenmatte (Keypad r4)", "gedruckt, 6 Kappen", "BX-ENC-130"],
        ["4", "1", "Platine BekantX Rev. B, 4 Lagen", f"{fmt(P.pcb_width)} × {fmt(P.pcb_depth)} × {fmt(P.pcb_t)} mm", "Pcb_Controller/"],
        ["5", "1", "OLED-Modul ER-OLED1.29-2", "Glas in die Tasche kleben", "Docs/datasheets/"],
        ["6", "8", f"Schraube M2.5 × {fmt(P.screw_len)}, Linsenkopf", "6 Platine (S1–S6), 2 Deckel; ISO 7045/14583", "–"],
        ["7", "2", "Senkholzschraube", f"Loch Ø{fmt(P.ear_hole_d)}, Senkung Ø{fmt(P.ear_cs_d)}; Länge nach Tischplatte", "–"],
        ["8", "1–2", "Kabelbinder, max. 3.2 mm breit", "Zugentlastung des Tischkabels", "–"],
    ]
    sh.table(24, 100, [10, 11, 62, 82, 35], rows, h=2.3, row_h=4.2)
    heights = [
        ["Einbauhöhen (Z von der Frontfläche ins Gehäuse)", "mm"],
        ["Frontplatte", f"0 … {fmt(P.face_t)}"],
        ["Tastenkappe vor der Front", fmt(P.cap_protrusion)],
        ["Platine, Bestückungsseite zur Front, Oberseite", fmt(P.pcb_top_z)],
        ["Platine unten (Dicke 1.6)", fmt(E.PCB_BOTTOM_Z)],
        ["Bauteile Rückseite, Hüllkörper bis", fmt(E.PCB_BOTTOM_Z + P.back_component_h)],
        ["Deckelunterseite (Deckel 2.4 dick)", fmt(E.LEDGE_Z)],
        ["Luft Bauteile – Deckel", fmt(E.LEDGE_Z - E.PCB_BOTTOM_Z - P.back_component_h)],
    ]
    sh.table(232, 100, [125, 45], heights, h=2.3, row_h=4.2)
    sh.text(24, 50.0, "Platine und Bauteile sind Hüllkörper aus dem Gehäuse-Skript (nicht aus dem Layout).", 2.4, "start")
    sh.text(24, 46.0, "Passprüfung mit dem Platinen-STEP: CAD/src/check_board_fit.py.", 2.4, "start")
    return sh

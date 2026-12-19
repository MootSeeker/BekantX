"""Drawing sheets of the case: views (BX-ENC-110, sheet 2) and sections (sheet 3)."""
from __future__ import annotations

import math

from drawing_common import (  # noqa: F401
    ARM_N, ARM_ORIGIN, ARM_U, CA, E, HW, NEG_X, NEG_Y, NEG_Z, P, SA, X, Y, Y_MAX, Z, Z_MAX, Sheet, View,
    arm_only, cut_away, fmt, sheet_fields)


def sheet_case_views(parts) -> Sheet:
    case = parts["case"]
    sh = Sheet("case_views")
    sh.frame(sheet_fields("Gehäuse – Ansichten", "Case r4 – Frontblock mit Arm (Druckteil 1 von 3)", "BX-ENC-110", 2,
                          "PLA (Prototyp), PETG (Endteil)", "1:1"))

    # ---- front view: camera on the -Z side, the user's right is -X
    ox1, oy1 = 124.0, 196.0
    v1 = View(sh, NEG_X, Y, paper=(ox1, oy1), name="front")
    v1.project(case)
    by = P.ui_y - P.button_hole_d / 2 - 1.2           # dimension lines of the button row start below the holes
    lvl = lambda down: -(by + down)                  # noqa: E731  paper offset: line `down` mm below the front edge
    chain = [56, 41, 26, 11, 0, -41, -56]
    for a, b in zip(chain, chain[1:]):
        v1.dim((a, by, 0), (b, by, 0), lvl(9))
    wy = E.WINDOW_Y0 - 1.2
    v1.dim((E.WINDOW_X1, wy, 0), (E.WINDOW_X0, wy, 0), lvl(16))
    v1.dim((HW, 0, 0), (-HW, 0, 0), -23)
    v1.dim((HW, 0, 0), (HW, P.block_depth, 0), 10)
    v1.dim((HW, 0, 0), (HW, Y_MAX, 0), 21, e2=(P.arm_tab_width / 2, Y_MAX, 0))
    v1.dim((P.arm_tab_width / 2, Y_MAX, 0), (-P.arm_tab_width / 2, Y_MAX, 0), 7)
    v1.dim((-HW, 0, 0), (-HW, P.ui_y, 0), -12, e2=(-56 - P.button_hole_d / 2, P.ui_y, 0))
    v1.centre_line((0, -1.5, 0), (0, Y_MAX + 1.5, 0), extra=2)
    r = P.button_hole_d / 2
    v1.leader((56 + r * math.cos(0.7), P.ui_y + r * math.sin(0.7)), (10, 10), "6× Ø10.6")
    v1.leader(((E.WINDOW_X0 + E.WINDOW_X1) / -2, E.WINDOW_Y1), (3, 6),
              f"Fenster {fmt(E.WINDOW_X1 - E.WINDOW_X0)} × {fmt(E.WINDOW_Y1 - E.WINDOW_Y0)}")
    ex = -P.ear_xs[0]
    ey = E.arm_yz(P.ear_xs[1], 0)[0]
    v1.leader((ex + P.ear_hole_d / 2, ey - 0.8), (6, -9), ["2× Ø4.5", "Senkung Ø8.5 (innen)"])
    v1.title(ox1 - 70, oy1 - 31, "Vorderansicht", "M 1:1")

    # ---- view from the lid side (camera +Z)
    ox2, oy2 = 305.0, 196.0
    v2 = View(sh, X, Y, paper=(ox2, oy2), name="inside")
    v2.project(case)
    for i, (x, y) in enumerate(P.pcb_boss_xy):
        v2.centre_cross((x, y, 0), P.boss_d / 2)
        px, py = v2.P((x, y, 0))
        v2.label(px + (3.4 if x <= 0 else -3.4), py + 3.2, f"S{i + 1}", 2.8, "start" if x <= 0 else "end")
    tw = P.tab_w / 2 + P.tab_side_clearance
    v2.dim((-tw, 1.5, 0), (tw, 1.5, 0), -8.5)
    lip = [-HW, P.snap_x[0][0], P.snap_x[0][1], P.snap_x[1][0], P.snap_x[1][1], HW]
    for a, b in zip(lip, lip[1:]):
        v2.dim((a, 3.0, 0), (b, 3.0, 0), -15, e1=(a, 0.0, 0), e2=(b, 0.0, 0))
    v2.dim((-HW, 0, 0), (HW, 0, 0), -23)
    v2.dim((HW, 0, 0), (HW, P.usb_y, 0), -10)
    v2.dim((HW, P.usb_y - P.usb_pocket_w / 2, 0), (HW, P.usb_y + P.usb_pocket_w / 2, 0), -20)
    v2.dim((-HW, 0, 0), (-HW, Y_MAX, 0), 10)
    for i, (x, y) in enumerate(P.led_xy):
        px, py = v2.P((x, y, 0))
        v2.label(px + 4.6, py - 1.0, f"L{i + 1}", 2.8)
    ya = Y_MAX + 5
    v2.cut_line((-22, -5), (-22, ya), "A", (-1, 0))
    v2.cut_line((-63, -5), (-63, ya), "G", (-1, 0))
    v2.cut_line((-76, P.ui_y), (72, P.ui_y), "B", (0, 1))
    v2.cut_line((-76, P.usb_y), (72, P.usb_y), "F", (0, 1))
    v2.title(ox2 - 70, oy2 - 31, "Ansicht von der Deckelseite (Innenseite)", "M 1:1")

    # ---- side view (camera +X): Y to the right, Z up
    ox3, oy3 = 52.0, 106.0
    v3 = View(sh, Y, Z, paper=(ox3, oy3), name="side")
    v3.project(case)
    H = P.block_height
    arm_end_lo = (0,) + E.arm_yz(P.arm_length, 0)
    arm_end_hi = (0,) + E.arm_yz(P.arm_length, P.arm_thickness)
    v3.dim((0, 0, 0), (0, 0, H), 12)
    v3.dim((0, 0, 0), (0, 0, E.USB_Z), 21, e2=(0, P.usb_y - 5, E.USB_Z))
    v3.dim((0, 0, 0), (0, P.block_depth, 0), -8)
    v3.dim((0, P.block_depth, 0), (0, Y_MAX, 0), -8, e2=arm_end_lo)
    v3.dim((0, 0, 0), (0, Y_MAX, 0), -16, e2=arm_end_lo)
    v3.dim((0, 0, 0), (0, P.usb_y, 0), -24, e2=(0, P.usb_y, E.USB_Z))
    v3.dim((0, Y_MAX, 0), (0, Y_MAX, Z_MAX), -22, e1=(0, P.block_depth, 0), e2=arm_end_hi)
    v3.dim((0,) + E.arm_yz(0, 0), arm_end_lo, -12)
    v3.dim(arm_end_lo, arm_end_hi, -8)
    hinge = (0, P.block_depth, 0)
    sh.line([v3.P(hinge), v3.P((0, P.block_depth + 32, 0))], "thin")
    v3.angle(hinge, (0, P.block_depth + 32, 0), (0,) + E.arm_yz(32, 0), 22.0)
    v3.leader((P.usb_y - 1.0, E.USB_Z + (P.usb_shell_h + 2 * P.usb_shell_clearance) / 2), (-5, 9),
              ["USB-C-Öffnung", f"{fmt(P.usb_shell_w + 2 * P.usb_shell_clearance)} × "
               f"{fmt(P.usb_shell_h + 2 * P.usb_shell_clearance)}"])
    v3.title(ox3, oy3 - 34, "Seitenansicht (von +X)", "M 1:1")

    # ---- arm view along the arm normal (true shape of the arm); the block part is cut away
    ox4, oy4 = 296.0, 84.0
    v4 = View(sh, X, ARM_U, origin_model=ARM_ORIGIN, paper=(ox4, oy4), name="arm")
    v4.project(arm_only(case))
    L = P.arm_length
    v4.dim((-P.arm_tab_width / 2, L), (P.arm_tab_width / 2, L), 8)
    s_hinge = E.S_END_WALL + P.hinge_len / 2
    v4.dim((0, s_hinge), (P.hinge_x[1], s_hinge), (L - s_hinge) + 15)
    v4.dim((P.hinge_x[1], P.ear_xs[1]), (P.ear_xs[0], P.ear_xs[1]), (L - P.ear_xs[1]) + 15)
    xr = HW
    v4.dim((xr, 0), (xr, P.arm_taper_start), -9)
    v4.dim((xr, P.arm_taper_start), (xr, P.arm_taper_end), -9, e2=(P.arm_tab_width / 2, P.arm_taper_end))
    v4.dim((xr, P.arm_taper_end), (xr, L), -9, e1=(P.arm_tab_width / 2, P.arm_taper_end),
           e2=(P.arm_tab_width / 2, L))
    v4.dim((xr, 0), (xr, P.ear_xs[1]), -20, e2=(P.ear_xs[0], P.ear_xs[1]))
    v4.dim((xr, 0), (xr, L), -30, e2=(P.arm_tab_width / 2, L))
    v4.centre_line((0, -2), (0, L + 2), extra=2)
    def lead(feature, tx, ty, text):
        fx, fy = v4.P(feature)
        v4.leader(feature, (tx - fx, ty - fy), text)

    hw = P.hinge_w / 2 + P.hinge_side_clearance
    lead((-P.ear_xs[0] + P.ear_hole_d / 2, P.ear_xs[1]), 222, 121, ["2× Ø4.5, Senkung Ø8.5", "x = ±63, s = 33.5"])
    lead((-P.tie_slot_x - P.tie_slot_w / 2, E.TIE_S), 222, 111, ["2× Kabelbinder-Schlitz", "3.2 × 4, x = ±4"])
    lead((-P.lid_screw_x, E.LID_SCREW_S - P.screw_pilot_d / 2), 222, 99, ["2× Kernloch Ø2.25", f"x = ±30, s = {fmt(E.LID_SCREW_S)}"])
    lead((-P.hinge_x[1] - hw, s_hinge), 250, 143, ["2× Scharniertasche", f"{fmt(2 * hw)} breit, x = ±22"])
    lead((-P.cable_exit_w / 2, L), 250, 154, "Kabelfenster 9 × 5")
    v4.title(ox4 - 70, oy4 - 16, "Ansicht in Richtung der Armnormalen (Deckelseite)", "M 1:1")

    # ---- position table
    ty = 62.0
    sh.text(24, ty + 1.5, "Lage der Merkmale (Modellkoordinaten: x von der Mittellinie, in der Vorderansicht + links; "
            "y von der Frontkante zum Arm; z von der Frontfläche ins Gehäuse)", 2.4, "start")
    ox_c = (E.WINDOW_X0 + E.WINDOW_X1) / 2
    oled_w = P.oled_glass_w + 2 * P.oled_pocket_clearance
    oled_h = P.oled_glass_h + 2 * P.oled_pocket_clearance
    usb_w = P.usb_shell_w + 2 * P.usb_shell_clearance
    usb_h = P.usb_shell_h + 2 * P.usb_shell_clearance
    rows = [
        ["Merkmal", "Anz.", "Mass", "x", "y"],
        ["Tastenloch", "6", f"Ø{fmt(P.button_hole_d)}", " / ".join(fmt(x) for x in sorted(P.button_x)), fmt(P.ui_y)],
        ["Anzeigefenster", "1", f"{fmt(E.WINDOW_X1 - E.WINDOW_X0)} × {fmt(E.WINDOW_Y1 - E.WINDOW_Y0)}",
         f"{fmt(ox_c)} (Mitte)", f"{fmt(P.ui_y)} (Mitte)"],
        ["OLED-Tasche (von innen)", "1", f"{fmt(oled_w)} × {fmt(oled_h)}, Boden {fmt(P.oled_bezel_t)}",
         f"{fmt(P.oled_glass_cx)} (Mitte)", f"{fmt(P.ui_y)} (Mitte)"],
        ["LED-Fenster / -Schacht L1", str(len(P.led_xy)), f"Ø{fmt(P.led_window_d)} / Ø{fmt(P.led_tube_od)} aussen",
         fmt(P.led_xy[0][0]), " / ".join(fmt(y) for _, y in P.led_xy)],
        ["Platinen-Dom S1–S3", "3", f"Ø{fmt(P.boss_d)}, Kernloch Ø{fmt(P.screw_pilot_d)}",
         " / ".join(fmt(x) for x, _ in P.pcb_boss_xy[:3]), fmt(P.pcb_boss_xy[0][1])],
        ["Platinen-Dom S4–S6", "3", f"Ø{fmt(P.boss_d)}, Kernloch Ø{fmt(P.screw_pilot_d)}",
         " / ".join(fmt(x) for x, _ in P.pcb_boss_xy[3:]), fmt(P.pcb_boss_xy[3][1])],
        ["USB-C-Öffnung (Wand +x)", "1", f"{fmt(usb_w)} × {fmt(usb_h)} (Langloch)", f"+{fmt(HW)} (Aussenfläche)",
         f"{fmt(P.usb_y)}, z = {fmt(E.USB_Z)}"],
        ["Schnapp-Lippen (Frontwand)", "2", f"{fmt(P.snap_x[0][1] - P.snap_x[0][0])} lang",
         f"{fmt(P.snap_x[0][0])}…{fmt(P.snap_x[0][1])} / {fmt(P.snap_x[1][0])}…{fmt(P.snap_x[1][1])}",
         "an der Frontwand"],
        ["Kernloch Deckelschraube", "2", f"Ø{fmt(P.screw_pilot_d)}, {fmt(P.lid_screw_depth)} tief",
         f"±{fmt(P.lid_screw_x)}", f"s = {fmt(E.LID_SCREW_S)} (Armebene)"],
        ["Bohrung Montageohr", "2", f"Ø{fmt(P.ear_hole_d)}, Senkung Ø{fmt(P.ear_cs_d)}", f"±{fmt(P.ear_xs[0])}",
         f"s = {fmt(P.ear_xs[1])} (Armebene)"],
        ["Scharniertasche (Armende)", "2", f"{fmt(P.hinge_w + 2 * P.hinge_side_clearance)} breit",
         f"±{fmt(P.hinge_x[1])}", "Armende"],
    ]
    sh.table(24, ty, [50, 9, 56, 50, 38], rows, h=2.3, row_h=3.9)
    return sh


def detail(sh, half, plane_dirs, axis, value, centre, half_size, paper_centre, scale, letter, title, note=None):
    """Detail view of a section: `centre` in local coordinates, square of 2 * half_size, at scale `scale`."""
    right, up = plane_dirs
    uc, vc = centre
    clip = (uc - half_size, vc - half_size, uc + half_size, vc + half_size)
    v = View(sh, right, up, paper=(paper_centre[0] - scale * uc, paper_centre[1] - scale * vc), scale=scale)
    v.project(half, clip=clip)
    v.section_faces(half, axis, value, "a", clip=clip)
    v.frame_rect(clip)
    x0, y0 = v.P((clip[0], clip[1]))
    sh.text(x0, y0 - 6.5, f"Detail {letter}", 4.0, "start", bold=True)
    sh.text(x0 + 24, y0 - 6.5, title, 3.2, "start")
    for i, ln in enumerate([note] if isinstance(note, str) else (note or [])):
        sh.text(x0, y0 - 11.5 - 4.0 * i, ln, 2.5, "start")
    return v


def sheet_case_sections(parts) -> Sheet:
    case = parts["case"]
    sh = Sheet("case_sections")
    sh.frame(sheet_fields("Gehäuse – Schnitte und Details", "Case r4 – Frontblock mit Arm (Druckteil 1 von 3)",
                          "BX-ENC-111", 3, "PLA (Prototyp), PETG (Endteil)", "2:1 / 5:1"))
    H, T = P.block_height, P.arm_thickness
    LZ = E.LEDGE_Z
    arm_end_lo = E.arm_yz(P.arm_length, 0)
    arm_end_hi = E.arm_yz(P.arm_length, T)

    # ---- A-A: x = -22 through the hinge pocket, the snap lip and the display window
    xa = -22.0
    half_a = cut_away(case, 0, xa, True)
    oxa, oya = 38.0, 170.0
    va = View(sh, Y, Z, paper=(oxa, oya), scale=2.0)
    va.project(half_a)
    va.section_faces(half_a, 0, xa, "a")
    va.dim((xa, 0, 0), (xa, 0, LZ), 10)
    va.dim((xa, 0, LZ), (xa, 0, H), 10)
    va.dim((xa, 0, 0), (xa, 0, H), 20)
    va.dim((xa, 0, 0), (xa, P.block_depth, 0), -9)
    va.dim((xa, 0, 0), (xa, Y_MAX, 0), -17, e2=(xa,) + arm_end_lo)
    va.dim((xa, 0, 8), (xa, P.wall_lower, 8), 0, outside=True)
    va.dim((xa,) + arm_end_lo, (xa,) + arm_end_hi, -8)
    va.leader((xa, 5.5, P.face_t / 2), (19, 10), "Frontplatte 2")
    va.leader((xa,) + E.arm_yz(38.0, P.arm_floor_t / 2), (22, -14), "Armboden 2")
    va.leader((xa, P.chamfer / 2, P.chamfer / 2), (10, -11), "Fase 3 × 45°")
    va.title(oxa, oya - 30, "Schnitt A–A (x = −22)", "M 2:1")
    # detail markers
    for (yc, zc), letter in (((3.0, 17.0), "D"), (E.arm_yz(E.S_END_WALL + 1, E.LEDGE_T + 0.6), "E")):
        c = va.P((xa, yc, zc))
        sh.circle(c, 12.0, "thin")
        sh.text(c[0] + (3.0 if letter == "D" else 8.5), c[1] + 13.0 if letter == "D" else c[1] + 11.5, letter, 4.0, "start", bold=True)

    # ---- details D (snap lip) and E (hinge pocket) of the section A-A
    detail(sh, half_a, (Y, Z), 0, xa, (3.0, 17.0), 6.0, (262, 252), 5.0, "D", "Schnapp-Lippe (M 5:1)",
           [f"Lippe ragt {fmt(E.SNAP_P)} über die Wand, Einlaufschräge {fmt(P.snap_lead_deg)}°,",
            f"Haltefläche {fmt(P.snap_retention_deg)}° (Werte siehe bekantx_enclosure.py)"])
    detail(sh, half_a, (Y, Z), 0, xa, E.arm_yz(E.S_END_WALL + 1, E.LEDGE_T + 0.6), 6.0, (350, 252), 5.0, "E",
           "Scharniertasche (M 5:1)",
           [f"Tasche {fmt(P.hinge_t + P.hinge_clearance)} hoch (Zunge {fmt(P.hinge_t)}), Spitzenspiel {fmt(P.hinge_tip_gap)},",
            f"Seitenspiel {fmt(P.hinge_side_clearance)} je Seite"])

    # ---- B-B: y = 22 through the button row (viewed from the front side, X to the right)
    yb = P.ui_y
    half_b = cut_away(cut_away(case, 1, yb, False), 1, P.block_depth + 2.0, True)
    oxb, oyb = 176.0, 76.0
    vb = View(sh, X, Z, paper=(oxb, oyb), scale=2.0)
    vb.project(half_b)
    vb.section_faces(half_b, 1, yb, "a")
    vb.dim((-HW, yb, 0), (-HW, yb, H), 12)
    vb.dim((-HW, yb, 0), (-HW, yb, LZ), 22)
    vb.dim((-HW, yb, LZ), (-HW, yb, H), 22)
    vb.dim((-HW, yb, 0), (HW, yb, 0), -9)
    vb.dim((-HW, yb, 8), (-HW + P.side_wall, yb, 8), 0, outside=True)
    vb.dim((HW - P.side_wall, yb, 8), (HW, yb, 8), 0, outside=True)
    vb.dim((-HW, yb, H), (-HW + P.rim, yb, H), 6)
    vb.dim((-HW + P.rim, yb, LZ), (-HW + P.side_wall, yb, LZ), 5.5)
    vb.leader((-48.5, yb, P.face_t / 2), (-6, -14), "Frontplatte 2")
    vb.leader((0.5 * (E.WINDOW_X1 + E.OLED_X1 + P.oled_pocket_clearance), yb, P.oled_bezel_t / 2), (10, 14),
              ["OLED-Tasche, Boden 0.8", f"Fenster {fmt(E.WINDOW_X1 - E.WINDOW_X0)} breit"])
    vb.leader((HW - P.chamfer / 2, yb, P.chamfer / 2), (8, -12), "Fase 3 × 45°")
    vb.label(*vb.P((56, yb, 0.35)), f"Ø{fmt(P.button_hole_d)}", 2.6, "middle")
    vb.title(oxb - 140, oyb - 28, f"Schnitt B–B (y = {fmt(yb)}, Blick von der Front)", "M 2:1")

    # ---- F: y = 31.5 through the USB-C opening
    yf = P.usb_y
    half_f = cut_away(cut_away(case, 1, yf, False), 1, P.block_depth + 2.0, True)
    vf = detail(sh, half_f, (X, Z), 1, yf, (65.5, 12.0), 7.0, (262, 170), 5.0, "F", "USB-C (y = 31.5, M 5:1)")
    z0, z1 = E.USB_Z - (P.usb_shell_h + 2 * P.usb_shell_clearance) / 2, E.USB_Z + (P.usb_shell_h + 2 * P.usb_shell_clearance) / 2
    vf.dim((E.USB_POCKET_X, yf, 15), (HW, yf, 15), 0, outside=True)
    vf.dim((HW, yf, z0), (HW, yf, z1), -9, e1=(E.USB_POCKET_X, yf, z0), e2=(E.USB_POCKET_X, yf, z1))

    # ---- G: x = -63 through the countersunk mounting hole of the ear
    xg = -P.ear_xs[0]
    half_g = cut_away(case, 0, xg, True)
    ear_c = E.arm_yz(P.ear_xs[1], P.ear_t / 2)
    vg = detail(sh, half_g, (Y, Z), 0, xg, ear_c, 7.0, (350, 170), 5.0, "G", "Montageohr (x = −63, M 5:1)")
    s0 = P.ear_xs[1]
    c3 = lambda s_, t_: (xg,) + E.arm_yz(s_, t_)                         # noqa: E731
    vg.dim(c3(s0 - P.ear_hole_d / 2, 0), c3(s0 + P.ear_hole_d / 2, 0), -8, prefix="Ø")
    vg.dim(c3(s0 - P.ear_cs_d / 2, P.ear_t), c3(s0 + P.ear_cs_d / 2, P.ear_t), 8, prefix="Ø")
    vg.dim(c3(s0 + 5.5, 0), c3(s0 + 5.5, P.ear_t), -5)
    return sh

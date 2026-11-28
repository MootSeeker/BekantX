"""Small 2D drawing toolkit for the enclosure drawings (SVG for the PDF, DXF for CAD programs).

A `Sheet` collects primitives in paper millimetres (origin bottom left, y up). A `View` maps a build123d shape to the
sheet with hidden line removal and adds dimensions, leaders and section hatching. Both outputs come from the same
primitives, so the PDF and the DXF always show the same drawing.
"""
from __future__ import annotations

import math
from html import escape

from build123d import Compound, GeomType, Plane

SHEET_W, SHEET_H = 420.0, 297.0          # A3 landscape
FONT = "Arial, Helvetica, sans-serif"
CAP = 0.716                              # cap height of Arial per em

# line styles: (stroke width mm, dash pattern mm, DXF layer, DXF linetype, DXF colour)
STYLES = {
    "visible": (0.50, None, "VISIBLE", "CONTINUOUS", 7),
    "hidden": (0.25, (2.4, 1.0), "HIDDEN", "HIDDEN", 8),
    "thin": (0.18, None, "THIN", "CONTINUOUS", 3),
    "center": (0.18, (9.0, 1.4, 1.4, 1.4), "CENTER", "CENTER", 1),
    "border": (0.70, None, "BORDER", "CONTINUOUS", 7),
    "table": (0.25, None, "BORDER", "CONTINUOUS", 7),
}
HATCH_ANGLES = {"a": (45, 1.6), "b": (135, 1.6), "c": (45, 3.0), "d": (0, 1.6)}


def fmt(x: float) -> str:
    s = f"{x:.2f}".rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s


def text_width(s: str, h: float) -> float:
    return len(s) * 0.56 * h / CAP


class Sheet:
    def __init__(self, name: str):
        self.name = name
        self.items: list[tuple] = []

    # ---- primitives (paper coordinates)
    def line(self, pts, style="thin", closed=False):
        pts = [(float(x), float(y)) for x, y in pts]
        if len(pts) >= 2:
            self.items.append(("line", pts, style, closed))

    def rect(self, x0, y0, x1, y1, style="thin"):
        self.line([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], style, closed=True)

    def fill(self, pts):
        self.items.append(("fill", [(float(x), float(y)) for x, y in pts]))

    def text(self, x, y, s, h=3.0, anchor="middle", rot=0.0, bold=False):
        self.items.append(("text", float(x), float(y), str(s), float(h), anchor, float(rot), bold))

    def hatch(self, loops, kind="a"):
        loops = [[(float(x), float(y)) for x, y in lp] for lp in loops if len(lp) >= 3]
        if loops:
            self.items.append(("hatch", loops, kind))

    def circle(self, c, r, style="thin"):
        n = max(24, int(2 * math.pi * r / 0.4))
        self.line([(c[0] + r * math.cos(2 * math.pi * i / n), c[1] + r * math.sin(2 * math.pi * i / n))
                   for i in range(n)], style, closed=True)

    def table(self, x, y_top, widths, rows, h=2.5, row_h=4.4, header=True):
        """Grid with left aligned cells. rows: list of lists of str. Returns the bottom y."""
        w = sum(widths)
        y = y_top
        for i, row in enumerate(rows):
            self.line([(x, y), (x + w, y)], "table")
            cx = x
            for cw, cell in zip(widths, row):
                self.text(cx + 1.2, y - row_h + 1.3, cell, h, "start", bold=(header and i == 0))
                cx += cw
            y -= row_h
        self.line([(x, y), (x + w, y)], "table")
        cx = x
        for cw in widths + [0]:
            self.line([(cx, y_top), (cx, y)], "table")
            cx += cw
        return y

    # ---- frame and title block
    def frame(self, fields: dict):
        self.rect(0, 0, SHEET_W, SHEET_H, "thin")
        self.rect(20, 10, SHEET_W - 10, SHEET_H - 10, "border")
        x0, y0, w = 230.0, 10.0, SHEET_W - 10 - 230.0
        rows = [("t", 17), ("a", 10), ("b", 10), ("c", 10)]
        h = sum(r[1] for r in rows)
        self.rect(x0, y0, x0 + w, y0 + h, "border")
        y = y0 + h
        # title row
        y -= 17
        self.line([(x0, y), (x0 + w, y)], "table")
        self.text(x0 + 3, y + 10.2, fields["title"], 6.0, "start", bold=True)
        self.text(x0 + 3, y + 3.6, fields["subtitle"], 3.2, "start")
        self.text(x0 + w - 3, y + 10.2, "BekantX", 4.5, "end", bold=True)
        self.text(x0 + w - 3, y + 3.6, "IKEA-BEKANT-Steuerung", 2.8, "end")
        cells = [
            [("Zeichnungs-Nr.", fields["number"], 70), ("Blatt", fields["sheet"], 25), ("Revision", fields["rev"], 25),
             ("Datum", fields["date"], 60)],
            [("Werkstoff", fields["material"], 95), ("Massstab", fields["scale"], 85)],
            [("Erstellt", fields["author"], 45), ("Lizenz", fields["licence"], 45), ("Quelle", fields["source"], 90)],
        ]
        for row, (_, rh) in zip(cells, rows[1:]):
            y -= rh
            self.line([(x0, y), (x0 + w, y)], "table")
            x = x0
            for label, value, cw in row:
                if x > x0:
                    self.line([(x, y), (x, y + rh)], "table")
                self.text(x + 1.5, y + rh - 3.0, label, 2.0, "start")
                self.text(x + 1.5, y + 2.2, value, 3.0, "start")
                x += cw

    # ---- output
    def svg(self) -> str:
        out = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{SHEET_W}mm" height="{SHEET_H}mm" '
               f'viewBox="0 0 {SHEET_W} {SHEET_H}" font-family="{FONT}">',
               '<rect width="100%" height="100%" fill="#ffffff"/>', "<defs>"]
        for k, (ang, sp) in HATCH_ANGLES.items():
            out.append(f'<pattern id="h{k}" patternUnits="userSpaceOnUse" width="{sp}" height="{sp}" '
                       f'patternTransform="rotate({90 - ang})"><line x1="0" y1="0" x2="0" y2="{sp}" '
                       f'stroke="#000" stroke-width="0.18"/></pattern>')
        out.append("</defs>")

        def sy(y):
            return SHEET_H - y

        for it in self.items:
            kind = it[0]
            if kind == "line":
                _, pts, style, closed = it
                w, dash, *_ = STYLES[style]
                d = "M" + " L".join(f"{x:.3f},{sy(y):.3f}" for x, y in pts) + (" Z" if closed else "")
                da = f' stroke-dasharray="{",".join(str(v) for v in dash)}"' if dash else ""
                out.append(f'<path d="{d}" fill="none" stroke="#000" stroke-width="{w}" stroke-linejoin="round" '
                           f'stroke-linecap="round"{da}/>')
            elif kind == "fill":
                d = "M" + " L".join(f"{x:.3f},{sy(y):.3f}" for x, y in it[1]) + " Z"
                out.append(f'<path d="{d}" fill="#000" stroke="none"/>')
            elif kind == "text":
                _, x, y, s, h, anchor, rot, bold = it
                a = {"start": "start", "middle": "middle", "end": "end"}[anchor]
                tr = f"translate({x:.3f},{sy(y):.3f})" + (f" rotate({-rot:.3f})" if rot else "")
                out.append(f'<text transform="{tr}" font-size="{h / CAP:.3f}" text-anchor="{a}" '
                           f'{"font-weight=\"bold\" " if bold else ""}fill="#000">{escape(s)}</text>')
            elif kind == "hatch":
                _, loops, k = it
                d = " ".join("M" + " L".join(f"{x:.3f},{sy(y):.3f}" for x, y in lp) + " Z" for lp in loops)
                out.append(f'<path d="{d}" fill="url(#h{k})" fill-rule="evenodd" stroke="none"/>')
        out.append("</svg>")
        return "\n".join(out)

    def dxf(self, path):
        import ezdxf
        from ezdxf.enums import TextEntityAlignment as TA

        doc = ezdxf.new("R2010", setup=True)
        doc.header["$INSUNITS"] = 4          # millimetres
        msp = doc.modelspace()
        for style, (w, _, layer, ltype, color) in STYLES.items():
            if layer not in doc.layers:
                doc.layers.add(layer, color=color, linetype=ltype, lineweight=int(w * 100))
        for layer, color in (("TEXT", 7), ("HATCH", 3), ("ARROW", 3)):
            doc.layers.add(layer, color=color)
        align = {"start": TA.LEFT, "middle": TA.CENTER, "end": TA.RIGHT}
        for it in self.items:
            kind = it[0]
            if kind == "line":
                _, pts, style, closed = it
                msp.add_lwpolyline(pts, close=closed, dxfattribs={"layer": STYLES[style][2]})
            elif kind == "fill":
                h = msp.add_hatch(color=3, dxfattribs={"layer": "ARROW"})
                h.set_solid_fill()
                h.paths.add_polyline_path(it[1], is_closed=True)
            elif kind == "text":
                _, x, y, s, hgt, anchor, rot, bold = it
                t = msp.add_text(s, height=hgt, rotation=rot, dxfattribs={"layer": "TEXT"})
                t.set_placement((x, y), align=align[anchor])
            elif kind == "hatch":
                _, loops, k = it
                ang, sp = HATCH_ANGLES[k]
                h = msp.add_hatch(color=3, dxfattribs={"layer": "HATCH"})
                h.set_pattern_fill("ANSI31", scale=sp / 3.175, angle=ang - 45)
                for i, lp in enumerate(loops):
                    h.paths.add_polyline_path(lp, is_closed=True, flags=1 if i == 0 else 0)
        doc.saveas(path)


# --------------------------------------------------------------------------
def _poly(edge, step=0.35):
    if edge.geom_type == GeomType.LINE:
        a, b = edge.start_point(), edge.end_point()
        return [(a.X, a.Y), (b.X, b.Y)]
    n = max(6, min(600, int(edge.length / step) + 1))
    pts = [edge.position_at(i / (n - 1)) for i in range(n)]
    return [(p.X, p.Y) for p in pts]


def chain(segments, tol=2e-3):
    """Join polylines to one closed loop (edges of a wire come in any order and direction)."""
    segs = [list(s) for s in segments if len(s) >= 2]
    if not segs:
        return []
    loop = segs.pop(0)
    while segs:
        end = loop[-1]
        for i, s in enumerate(segs):
            if math.dist(end, s[0]) < tol:
                loop += s[1:]
            elif math.dist(end, s[-1]) < tol:
                loop += s[-2::-1]
            else:
                continue
            segs.pop(i)
            break
        else:
            break
    return loop


def clip_polyline(pts, rect):
    """Liang-Barsky clipping of a polyline to rect = (u0, v0, u1, v1); returns a list of polylines."""
    u0, v0, u1, v1 = rect
    out, cur = [], []
    for (ax, ay), (bx, by) in zip(pts, pts[1:]):
        dx, dy = bx - ax, by - ay
        t0, t1 = 0.0, 1.0
        ok = True
        for pp, qq in ((-dx, ax - u0), (dx, u1 - ax), (-dy, ay - v0), (dy, v1 - ay)):
            if abs(pp) < 1e-12:
                if qq < 0:
                    ok = False
                    break
                continue
            r = qq / pp
            if pp < 0:
                if r > t1:
                    ok = False
                    break
                t0 = max(t0, r)
            else:
                if r < t0:
                    ok = False
                    break
                t1 = min(t1, r)
        if not ok:
            if len(cur) >= 2:
                out.append(cur)
            cur = []
            continue
        a2 = (ax + t0 * dx, ay + t0 * dy)
        b2 = (ax + t1 * dx, ay + t1 * dy)
        if cur and math.dist(cur[-1], a2) < 1e-9:
            cur.append(b2)
        else:
            if len(cur) >= 2:
                out.append(cur)
            cur = [a2, b2]
    if len(cur) >= 2:
        out.append(cur)
    return out


def clip_polygon(poly, rect):
    """Sutherland-Hodgman clipping of a polygon to a rectangle."""
    u0, v0, u1, v1 = rect

    def run(pts, inside, inter):
        res = []
        for i, cur in enumerate(pts):
            prev = pts[i - 1]
            if inside(cur):
                if not inside(prev):
                    res.append(inter(prev, cur))
                res.append(cur)
            elif inside(prev):
                res.append(inter(prev, cur))
        return res

    def ix(x):
        return lambda a, b: (x, a[1] + (b[1] - a[1]) * (x - a[0]) / (b[0] - a[0]))

    def iy(y):
        return lambda a, b: (a[0] + (b[0] - a[0]) * (y - a[1]) / (b[1] - a[1]), y)

    pts = list(poly)
    for inside, inter in ((lambda p: p[0] >= u0, ix(u0)), (lambda p: p[0] <= u1, ix(u1)),
                          (lambda p: p[1] >= v0, iy(v0)), (lambda p: p[1] <= v1, iy(v1))):
        if not pts:
            break
        pts = run(pts, inside, inter)
    return pts


class View:
    """One view: local 2D coordinates (u right, v up) of a model, placed on the sheet at `origin` with `scale`.
    `right` and `up` are model directions; the camera sits on the side of right x up (towards the viewer)."""

    def __init__(self, sheet: Sheet, right, up, origin_model=(0, 0, 0), paper=(0, 0), scale=1.0, name=""):
        self.sheet, self.scale, self.name = sheet, scale, name
        r = _unit(right)
        u = _unit(up)
        w = (r[1] * u[2] - r[2] * u[1], r[2] * u[0] - r[0] * u[2], r[0] * u[1] - r[1] * u[0])
        self.r, self.u, self.w, self.o = r, u, w, origin_model
        self.plane = Plane(origin=origin_model, x_dir=r, z_dir=w)
        self.paper = paper

    # ---- coordinates
    def L(self, p):
        """Model point -> local (u, v)."""
        d = [p[i] - self.o[i] for i in range(3)]
        return (sum(d[i] * self.r[i] for i in range(3)), sum(d[i] * self.u[i] for i in range(3)))

    def P(self, p):
        """Model point (3) or local point (2) -> paper."""
        uv = self.L(p) if len(p) == 3 else p
        return (self.paper[0] + self.scale * uv[0], self.paper[1] + self.scale * uv[1])

    # ---- geometry
    def project(self, shape, hidden=False, style="visible", clip=None):
        """Draw the visible edges (and optionally the hidden ones) of `shape`; clip = (u0, v0, u1, v1) local."""
        local = self.plane.to_local_coords(shape)
        vis, hid = local.project_to_viewport((0, 0, 1000), (0, 1, 0), (0, 0, 0))
        groups = [(vis, style)] + ([(hid, "hidden")] if hidden else [])
        for edges, st in groups:
            for e in edges:
                pts = _poly(e)
                for seg in (clip_polyline(pts, clip) if clip else [pts]):
                    self.sheet.line([self.P(p) for p in seg], st)
        return vis

    def section_faces(self, half, axis: int, value: float, kind="a", clip=None):
        """Hatch the faces of `half` that lie in the cutting plane (normal along +/-axis)."""
        faces = []
        for f in half.faces():
            if f.geom_type != GeomType.PLANE:
                continue
            c, n = f.center(), f.normal_at()
            if abs((c.X, c.Y, c.Z)[axis] - value) < 1e-3 and abs(abs((n.X, n.Y, n.Z)[axis]) - 1) < 1e-6:
                faces.append(f)
        loops = []
        for f in faces:
            lf = self.plane.to_local_coords(f)
            for w in [lf.outer_wire()] + list(lf.inner_wires()):
                loop = chain([_poly(e) for e in w.edges()])
                if clip:
                    loop = clip_polygon(loop, clip)
                loops.append([self.P(p) for p in loop])
        self.sheet.hatch(loops, kind)
        return len(faces)

    def frame_rect(self, clip, label=None):
        """Frame of a detail view with the clip rectangle (local coordinates)."""
        (u0, v0, u1, v1) = clip
        a, b = self.P((u0, v0)), self.P((u1, v1))
        self.sheet.rect(a[0], a[1], b[0], b[1], "table")

    def cut_line(self, p1, p2, letter, look, arm=7.0, seg=6.0, h=3.6):
        """Cutting plane line from p1 to p2 (model/local points) with arrows along `look` (local unit vector)."""
        s = self.sheet
        a, b = self.P(p1), self.P(p2)
        d = _unit2((b[0] - a[0], b[1] - a[1]))
        s.line([a, b], "center")
        lk = _unit2(look)
        for e, inward in ((a, d), (b, (-d[0], -d[1]))):
            end = (e[0] + inward[0] * seg, e[1] + inward[1] * seg)
            s.line([e, end], "visible")
            tip = (e[0] + lk[0] * arm, e[1] + lk[1] * arm)
            s.line([e, tip], "visible")
            self._arrow(tip, lk, length=3.0, half=0.8)
            s.text(tip[0] + lk[0] * 3.0, tip[1] + lk[1] * 3.0 - h * 0.35, letter, h, "middle", bold=True)

    # ---- annotations
    def label(self, x, y, s, h=3.0, anchor="start", rot=0.0, bold=False):
        self.sheet.text(x, y, s, h, anchor, rot, bold)

    def centre_cross(self, c, r, extra=2.0):
        p = self.P(c)
        e = r * self.scale + extra
        self.sheet.line([(p[0] - e, p[1]), (p[0] + e, p[1])], "center")
        self.sheet.line([(p[0], p[1] - e), (p[0], p[1] + e)], "center")

    def centre_line(self, p1, p2, extra=3.0):
        a, b = self.P(p1), self.P(p2)
        d = _unit2((b[0] - a[0], b[1] - a[1]))
        self.sheet.line([(a[0] - d[0] * extra, a[1] - d[1] * extra), (b[0] + d[0] * extra, b[1] + d[1] * extra)],
                        "center")

    def _arrow(self, tip, q, length=2.4, half=0.45):
        px, py = -q[1], q[0]
        self.sheet.fill([tip, (tip[0] - q[0] * length + px * half, tip[1] - q[1] * length + py * half),
                         (tip[0] - q[0] * length - px * half, tip[1] - q[1] * length - py * half)])

    def dim(self, p1, p2, off, text=None, prefix="", suffix="", h=2.8, ext_from=None, outside=None, tpos=0.5,
            e1=None, e2=None):
        """Aligned dimension between two points (model or local). `off` = paper mm of the dimension line from
        the points, positive to the left of the direction p1 -> p2. `ext_from`: paper offset where the
        extension lines start (default: at the points)."""
        s = self.sheet
        a, b = self.P(p1), self.P(p2)
        ab = (b[0] - a[0], b[1] - a[1])
        ln = math.hypot(*ab)
        if ln < 1e-6:
            return
        d = (ab[0] / ln, ab[1] / ln)
        n = (-d[1], d[0])
        sg = 1.0 if off >= 0 else -1.0
        la = (a[0] + n[0] * off, a[1] + n[1] * off)
        lb = (b[0] + n[0] * off, b[1] + n[1] * off)
        gap = 0.8 if ext_from is None else ext_from
        for pt, e in ((a, e1), (b, e2)):
            start = self.P(e) if e is not None else pt
            s.line([(start[0] + n[0] * sg * gap, start[1] + n[1] * sg * gap),
                    (pt[0] + n[0] * (off + sg * 1.8), pt[1] + n[1] * (off + sg * 1.8))], "thin")
        ul = self.L(p1) if len(p1) == 3 else p1
        vl = self.L(p2) if len(p2) == 3 else p2
        val = math.hypot(vl[0] - ul[0], vl[1] - ul[1])
        label = prefix + (text if text is not None else fmt(val)) + suffix
        tw = text_width(label, h)
        ang = math.degrees(math.atan2(d[1], d[0]))
        t = d
        if ang > 90.0 + 1e-6 or ang <= -90.0 + 1e-6:
            t = (-d[0], -d[1])
            ang = math.degrees(math.atan2(t[1], t[0]))
        up = (-t[1], t[0])
        out = outside if outside is not None else ln < tw + 2 * 2.4 + 1.5
        if not out:
            s.line([la, lb], "thin")
            self._arrow(la, (-d[0], -d[1]))
            self._arrow(lb, d)
            mx = la[0] + (lb[0] - la[0]) * tpos
            my = la[1] + (lb[1] - la[1]) * tpos
            s.text(mx + up[0] * 0.9, my + up[1] * 0.9, label, h, "middle", ang)
        else:
            s.line([(la[0] - d[0] * 4.5, la[1] - d[1] * 4.5), (lb[0] + d[0] * 4.5, lb[1] + d[1] * 4.5)], "thin")
            self._arrow(la, d)
            self._arrow(lb, (-d[0], -d[1]))
            end = lb if t == d else la
            sgn = 1 if t == d else -1
            pos = (end[0] + d[0] * sgn * 5.5 + up[0] * 0.9, end[1] + d[1] * sgn * 5.5 + up[1] * 0.9)
            s.text(pos[0], pos[1], label, h, "start", ang)

    def leader(self, feature, to, text, shelf=None, h=2.8, arrow=True, bold=False):
        """Leader from a feature point (model/local) to a paper offset `to` = (dx, dy) from the feature, then a
        horizontal shelf with the text. Multi-line text: pass a list."""
        s = self.sheet
        f = self.P(feature)
        e = (f[0] + to[0], f[1] + to[1])
        lines = [text] if isinstance(text, str) else list(text)
        w = max(text_width(t, h) for t in lines) + 1.2
        direction = 1 if to[0] >= 0 else -1
        sh = (e[0] + direction * w, e[1])
        s.line([f, e] + ([sh] if shelf is None or shelf else []), "thin")
        if arrow:
            d = _unit2((f[0] - e[0], f[1] - e[1]))
            self._arrow(f, d)
        for i, t in enumerate(lines):
            y = e[1] + 0.9 + (len(lines) - 1 - i) * (h + 1.2)
            if direction > 0:
                s.text(e[0] + 0.6, y, t, h, "start", bold=bold)
            else:
                s.text(e[0] - 0.6, y, t, h, "end", bold=bold)

    def angle(self, vertex, p1, p2, radius, text=None, h=2.8, label_dr=3.0):
        """Angle dimension between the rays vertex -> p1 and vertex -> p2 (model/local points)."""
        s = self.sheet
        v = self.P(vertex)
        a1 = math.atan2(self.P(p1)[1] - v[1], self.P(p1)[0] - v[0])
        a2 = math.atan2(self.P(p2)[1] - v[1], self.P(p2)[0] - v[0])
        da = (a2 - a1 + math.pi) % (2 * math.pi) - math.pi
        n = max(8, int(abs(da) * radius / 0.5))
        pts = [(v[0] + radius * math.cos(a1 + da * i / n), v[1] + radius * math.sin(a1 + da * i / n))
               for i in range(n + 1)]
        s.line(pts, "thin")
        for a, sgn in ((a1, 1 if da < 0 else -1), (a1 + da, -1 if da < 0 else 1)):
            tip = (v[0] + radius * math.cos(a), v[1] + radius * math.sin(a))
            tang = (-math.sin(a) * sgn, math.cos(a) * sgn)
            self._arrow(tip, (-tang[0], -tang[1]), length=2.4)
        mid = a1 + da / 2
        label = text or f"{fmt(abs(math.degrees(da)))}°"
        s.text(v[0] + (radius + label_dr) * math.cos(mid), v[1] + (radius + label_dr) * math.sin(mid) - 1.0,
               label, h, "middle")

    def title(self, x, y, text, scale_text, h=4.0):
        self.sheet.text(x, y, text, h, "start", bold=True)
        self.sheet.text(x + text_width(text, h) * 1.04 + 2, y, scale_text, h * 0.8, "start")


def _unit(v):
    n = math.sqrt(sum(c * c for c in v))
    return tuple(c / n for c in v)


def _unit2(v):
    n = math.hypot(*v)
    return (v[0] / n, v[1] / n)

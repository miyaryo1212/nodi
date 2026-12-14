#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-P-2.0
"""Write hardware/nodi.kicad_pcb from the schematic's netlist.

    hardware/kicad.sh python3 gen/gen_pcb.py build/netlist.net nodi.kicad_pcb

Needs KiCad's `pcbnew` Python module (hardware/kicad.sh provides it).

Placement and routing are written out below as coordinates. Nets, values
and footprints come from the netlist, so the board cannot drift away from
the schematic; `make drc` checks that again (schematic parity) together
with the design rules. Once generated, the board is an ordinary KiCad
file. Editing it in KiCad is fine; running this script again overwrites it.

All coordinates here are in millimetres in the board's own frame:

    x: 0 = left edge of the body, to the right
    y: 0 = tip of the plug, towards the back
    seen from the component side, plug pointing up
"""

import math
import os
import sys

import pcbnew
from pcbnew import B_Cu, F_Cu, FromMM, VECTOR2I

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT_LIB = os.path.join(HERE, "..", "lib", "nodi.pretty")
STOCK_LIBS = os.environ.get("KICAD_FOOTPRINT_DIR", "/usr/share/kicad/footprints")

# ---- outline (keep in step with case/case.scad) ------------------------------
TONGUE_W = 12.0    # the part that goes into the socket
TONGUE_L = 13.0    # 12 mm exposed + 1 mm held by the front wall of the case
BODY_W = 14.0      # wider than the plug: its shoulders hold the board in the case
BODY_L = 8.0
BOARD_L = TONGUE_L + BODY_L
TIP_CHAMFER = 0.5
SHOULDER_FILLET = 0.5   # inside corner; a 1 mm milling bit cannot do less
FRONT_ROUND = 0.3
REAR_ROUND = 1.0
THICKNESS = 1.6

X0 = (BODY_W - TONGUE_W) / 2    # left edge of the plug
X1 = X0 + TONGUE_W              # right edge of the plug
CX = BODY_W / 2                 # centre line

# where the board sits on the KiCad sheet
ORIGIN = (100.0, 80.0)

# ---- track and via sizes ---------------------------------------------------
W_SIGNAL = 0.2
W_USB = 0.25
W_POWER = 0.4
W_GND = 0.3
VIA_D = 0.6
VIA_DRILL = 0.3

# ---- placement: ref -> (x, y, rotation in degrees, counter-clockwise) ------
PLACEMENT = {
    "J1": (CX, 0.0, 0),          # origin of the footprint: tip centre
    "U1": (3.6, 16.2, 0),        # GPIO pins left, supply and USB pins right
    "U2": (8.6, 15.1, 270),      # rows across, so that D-/D+ run through it
    "C1": (3.98, 13.9, 0),       # pad 1 (+5V) straight below the VBUS contact
    "C2": (5.95, 13.9, 180),     # pad 1 (V33) right, above U1 pin 10
    "C3": (0.95, 19.35, 90),     # pad 1 (+5V) at the bottom, next to D1 VDD
    "C4": (8.6, 18.08, 270),     # pad 1 (+5V) on top, right below U2 pin 5
    "D1": (3.2, 19.35, 0),       # DIN top left, VDD bottom left
    "R1": (10.06, 18.2, 0),      # pad 1 (D+) below the D+ track
    "JP1": (11.9, 18.9, 270),    # pad 1 (BOOT) on top
}


def P(x, y):
    return VECTOR2I(FromMM(ORIGIN[0] + x), FromMM(ORIGIN[1] + y))


# ---- netlist ---------------------------------------------------------------

def parse_sexpr(text):
    """A small s-expression reader: lists of lists and strings."""
    stack = [[]]
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == "(":
            stack.append([])
            i += 1
        elif c == ")":
            done = stack.pop()
            stack[-1].append(done)
            i += 1
        elif c == '"':
            j = i + 1
            out = []
            while text[j] != '"':
                if text[j] == "\\":
                    j += 1
                out.append(text[j])
                j += 1
            stack[-1].append("".join(out))
            i = j + 1
        elif c.isspace():
            i += 1
        else:
            j = i
            while j < n and not text[j].isspace() and text[j] not in "()":
                j += 1
            stack[-1].append(text[i:j])
            i = j
    return stack[0][0]


def child(node, name):
    for item in node:
        if isinstance(item, list) and item and item[0] == name:
            return item
    return None


def children(node, name):
    return [i for i in node if isinstance(i, list) and i and i[0] == name]


def read_netlist(path):
    with open(path) as handle:
        tree = parse_sexpr(handle.read())
    components = {}
    for comp in children(child(tree, "components"), "comp"):
        ref = child(comp, "ref")[1]
        fields = {}
        fields_node = child(comp, "fields")
        if fields_node:
            for field in children(fields_node, "field"):
                name = child(field, "name")[1]
                fields[name] = field[2] if len(field) > 2 else ""
        tstamps = child(comp, "tstamps")[1]
        sheetpath = child(comp, "sheetpath")
        components[ref] = {
            "value": child(comp, "value")[1],
            "footprint": child(comp, "footprint")[1],
            "fields": fields,
            "uuid": tstamps,
            "sheet_tstamps": child(sheetpath, "tstamps")[1],
            "sheet_name": child(sheetpath, "names")[1],
            "description": (child(comp, "description")
                            or child(child(comp, "libsource"), "description")
                            or ["", ""])[1],
            "datasheet": (child(comp, "datasheet") or ["", ""])[1],
        }
    pads = {}   # (ref, pad) -> (net, pin function, pin type)
    nets = []
    for net in children(child(tree, "nets"), "net"):
        name = child(net, "name")[1]
        nets.append(name)
        for node in children(net, "node"):
            function = child(node, "pinfunction")
            pintype = child(node, "pintype")
            pads[(child(node, "ref")[1], child(node, "pin")[1])] = (
                name,
                function[1] if function else "",
                pintype[1] if pintype else "",
            )
    return components, nets, pads


# ---- board -----------------------------------------------------------------

class Board:
    def __init__(self, netlist_path):
        self.components, net_names, self.pad_nets = read_netlist(netlist_path)
        self.board = pcbnew.CreateEmptyBoard()
        self.nets = {}
        for name in net_names:
            net = pcbnew.NETINFO_ITEM(self.board, name)
            self.board.Add(net)
            self.nets[name] = net
        self.footprints = {}

    def net(self, name):
        for candidate in (name, "/" + name):
            if candidate in self.nets:
                return self.nets[candidate]
        raise KeyError("no net %r in the netlist" % name)

    # -- footprints -----------------------------------------------------
    def place_all(self):
        for ref, comp in sorted(self.components.items()):
            if ref not in PLACEMENT:
                raise SystemExit("no placement for %s" % ref)
            nickname, name = comp["footprint"].split(":")
            if nickname == "nodi":
                directory = PROJECT_LIB
            else:
                directory = os.path.join(STOCK_LIBS, nickname + ".pretty")
            fp = pcbnew.FootprintLoad(directory, name)
            if fp is None:
                raise SystemExit("footprint %s not found" % comp["footprint"])
            fp.SetFPID(pcbnew.LIB_ID(nickname, name))
            fp.SetReference(ref)
            fp.SetValue(comp["value"])
            fp.SetPath(pcbnew.KIID_PATH(
                "%s%s" % (comp["sheet_tstamps"], comp["uuid"])))
            fp.SetSheetname(comp["sheet_name"])
            fp.SetSheetfile("nodi.kicad_sch")
            if comp["description"]:
                fp.SetField("Description", comp["description"])
                fp.GetField("Description").SetVisible(False)
            for key, value in comp["fields"].items():
                if key in ("Footprint", "Datasheet", "Description"):
                    continue
                fp.SetField(key, value)
                fp.GetField(key).SetVisible(False)
            if comp["datasheet"]:
                fp.SetField("Datasheet", comp["datasheet"])
                fp.GetField("Datasheet").SetVisible(False)

            x, y, angle = PLACEMENT[ref]
            fp.SetPosition(P(x, y))
            fp.SetOrientationDegrees(angle)

            for pad in fp.Pads():
                key = (ref, pad.GetNumber())
                if key not in self.pad_nets:
                    raise SystemExit("%s pad %s is not in the netlist"
                                     % (ref, pad.GetNumber()))
                net_name, function, pintype = self.pad_nets[key]
                pad.SetNet(self.nets[net_name])
                pad.SetPinFunction(function)
                pad.SetPinType(pintype)

            # The board is too small for reference text on the silkscreen;
            # the references stay on the F.Fab layer.
            fp.Reference().SetVisible(False)
            self.board.Add(fp)
            self.footprints[ref] = fp

    def pad(self, ref, number):
        """Pad centre in board coordinates (mm)."""
        for pad in self.footprints[ref].Pads():
            if pad.GetNumber() == str(number):
                position = pad.GetPosition()
                return (pcbnew.ToMM(position.x) - ORIGIN[0],
                        pcbnew.ToMM(position.y) - ORIGIN[1])
        raise KeyError("%s has no pad %s" % (ref, number))

    def expect(self, ref, number, x, y, net):
        """Fail loudly if a footprint is not turned the way the routing
        below assumes, or if the netlist changed under it."""
        px, py = self.pad(ref, number)
        if abs(px - x) > 0.02 or abs(py - y) > 0.02:
            raise SystemExit("%s pad %s is at (%.3f, %.3f), expected "
                             "(%.3f, %.3f)" % (ref, number, px, py, x, y))
        actual = self.pad_nets[(ref, str(number))][0].lstrip("/")
        if actual != net:
            raise SystemExit("%s pad %s is on net %s, expected %s"
                             % (ref, number, actual, net))

    # -- copper -----------------------------------------------------------
    def track(self, net, points, width, layer=F_Cu):
        net_item = self.net(net)
        for start, end in zip(points, points[1:]):
            if start == end:
                continue
            segment = pcbnew.PCB_TRACK(self.board)
            segment.SetStart(P(*start))
            segment.SetEnd(P(*end))
            segment.SetWidth(FromMM(width))
            segment.SetLayer(layer)
            segment.SetNet(net_item)
            self.board.Add(segment)

    def via(self, net, x, y):
        via = pcbnew.PCB_VIA(self.board)
        via.SetPosition(P(x, y))
        via.SetViaType(pcbnew.VIATYPE_THROUGH)
        via.SetLayerPair(F_Cu, B_Cu)
        via.SetDrill(FromMM(VIA_DRILL))
        via.SetWidth(F_Cu, FromMM(VIA_D))
        via.SetNet(self.net(net))
        self.board.Add(via)
        return (x, y)

    def ground_plane(self):
        zone = pcbnew.ZONE(self.board)
        zone.SetLayer(B_Cu)
        zone.SetNet(self.net("GND"))
        zone.SetZoneName("GND")
        outline = zone.Outline()
        outline.NewOutline()
        for x, y in [(-1, -1), (BODY_W + 1, -1), (BODY_W + 1, BOARD_L + 1),
                     (-1, BOARD_L + 1)]:
            outline.Append(P(x, y).x, P(x, y).y)
        zone.SetLocalClearance(FromMM(0.2))
        zone.SetMinThickness(FromMM(0.2))
        zone.SetPadConnection(pcbnew.ZONE_CONNECTION_FULL)
        zone.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
        self.board.Add(zone)
        return zone

    # -- drawings -----------------------------------------------------------
    def line(self, a, b, layer, width=0.1):
        shape = pcbnew.PCB_SHAPE(self.board)
        shape.SetShape(pcbnew.SHAPE_T_SEGMENT)
        shape.SetStart(P(*a))
        shape.SetEnd(P(*b))
        shape.SetLayer(layer)
        shape.SetWidth(FromMM(width))
        self.board.Add(shape)

    def arc(self, start, centre, end, layer, width=0.1):
        """Arc of less than half a turn from start to end around centre."""
        radius = math.hypot(start[0] - centre[0], start[1] - centre[1])
        mx = (start[0] + end[0]) / 2 - centre[0]
        my = (start[1] + end[1]) / 2 - centre[1]
        scale = radius / math.hypot(mx, my)
        middle = (centre[0] + mx * scale, centre[1] + my * scale)
        shape = pcbnew.PCB_SHAPE(self.board)
        shape.SetShape(pcbnew.SHAPE_T_ARC)
        shape.SetArcGeometry(P(*start), P(*middle), P(*end))
        shape.SetLayer(layer)
        shape.SetWidth(FromMM(width))
        self.board.Add(shape)

    def text(self, body, x, y, layer, size=0.8, thickness=0.12, angle=0,
             mirrored=False):
        item = pcbnew.PCB_TEXT(self.board)
        item.SetText(body)
        item.SetPosition(P(x, y))
        item.SetLayer(layer)
        item.SetTextSize(VECTOR2I(FromMM(size), FromMM(size)))
        item.SetTextThickness(FromMM(thickness))
        item.SetTextAngleDegrees(angle)
        item.SetMirrored(mirrored)
        item.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_CENTER)
        item.SetVertJustify(pcbnew.GR_TEXT_V_ALIGN_CENTER)
        self.board.Add(item)

    def outline(self):
        edge = pcbnew.Edge_Cuts
        c, f, r, q = TIP_CHAMFER, SHOULDER_FILLET, FRONT_ROUND, REAR_ROUND
        t, w, length = TONGUE_L, BODY_W, BOARD_L
        # clockwise from the tip, starting at its left chamfer
        self.line((X0 + c, 0), (X1 - c, 0), edge)
        self.line((X1 - c, 0), (X1, c), edge)
        self.line((X1, c), (X1, t - f), edge)
        self.arc((X1, t - f), (X1 + f, t - f), (X1 + f, t), edge)
        self.line((X1 + f, t), (w - r, t), edge)
        self.arc((w - r, t), (w - r, t + r), (w, t + r), edge)
        self.line((w, t + r), (w, length - q), edge)
        self.arc((w, length - q), (w - q, length - q), (w - q, length), edge)
        self.line((w - q, length), (q, length), edge)
        self.arc((q, length), (q, length - q), (0, length - q), edge)
        self.line((0, length - q), (0, t + r), edge)
        self.arc((0, t + r), (r, t + r), (r, t), edge)
        self.line((r, t), (X0 - f, t), edge)
        self.arc((X0 - f, t), (X0 - f, t - f), (X0, t - f), edge)
        self.line((X0, t - f), (X0, c), edge)
        self.line((X0, c), (X0 + c, 0), edge)


def route(b):
    # The routing below is written against these pad positions.
    b.expect("J1", 1, 3.5, 4.75, "+5V")
    b.expect("J1", 2, 6.0, 5.25, "D-")
    b.expect("J1", 3, 8.0, 5.25, "D+")
    b.expect("J1", 4, 10.5, 4.75, "GND")
    b.expect("U1", 4, 1.5, 16.7, "LED_DIN")
    b.expect("U1", 6, 5.7, 17.2, "D+")
    b.expect("U1", 7, 5.7, 16.7, "D-")
    b.expect("U1", 8, 5.7, 16.2, "GND")
    b.expect("U1", 9, 5.7, 15.7, "+5V")
    b.expect("U1", 10, 5.7, 15.2, "V33")
    b.expect("U2", 3, 7.65, 13.9625, "D-")
    b.expect("U2", 2, 8.6, 13.9625, "GND")
    b.expect("U2", 1, 9.55, 13.9625, "D+")
    b.expect("U2", 4, 7.65, 16.2375, "D-")
    b.expect("U2", 5, 8.6, 16.2375, "+5V")
    b.expect("U2", 6, 9.55, 16.2375, "D+")
    b.expect("C1", 1, 3.5, 13.9, "+5V")
    b.expect("C1", 2, 4.46, 13.9, "GND")
    b.expect("C2", 1, 6.43, 13.9, "V33")
    b.expect("C2", 2, 5.47, 13.9, "GND")
    b.expect("C3", 1, 0.95, 19.83, "+5V")
    b.expect("C3", 2, 0.95, 18.87, "GND")
    b.expect("C4", 1, 8.6, 17.6, "+5V")
    b.expect("C4", 2, 8.6, 18.56, "GND")
    b.expect("D1", 3, 2.525, 18.725, "LED_DIN")
    b.expect("D1", 2, 3.875, 18.725, "GND")
    b.expect("D1", 4, 2.525, 19.975, "+5V")
    b.expect("R1", 1, 9.55, 18.2, "D+")
    b.expect("R1", 2, 10.57, 18.2, "BOOT")
    b.expect("JP1", 1, 11.9, 18.4, "BOOT")
    b.expect("JP1", 2, 11.9, 19.4, "V33")

    contact_end = 8.5   # where the plug contacts end

    # ---- USB data: plug -> through U2 -> U1 ------------------------------
    # D- is the left line. It runs through U2 pins 3 and 4, then turns left
    # into U1 pin 7 (UDM).
    b.track("D-", [(6.0, contact_end), (6.0, 9.6), (7.65, 11.25),
                   (7.65, 16.7), (5.7, 16.7)], W_USB)
    # D+ runs through U2 pins 1 and 6, goes on down through R1 pad 1,
    # passes below C4 (which sits against U2 pin 5) and comes back up into
    # U1 pin 6 (UDP).
    b.track("D+", [(8.0, contact_end), (8.0, 9.6), (9.55, 11.15),
                   (9.55, 19.3), (7.0, 19.3), (7.0, 17.2), (5.7, 17.2)],
            W_USB)

    # ---- +5V -----------------------------------------------------------------
    # top: plug -> C1 -> under U1 -> pin 9
    b.track("+5V", [(3.5, contact_end), (3.5, 13.9)], W_POWER)
    b.track("+5V", [(3.5, 13.9), (3.5, 15.7), (5.7, 15.7)], 0.3)
    # bottom: from a via under U1 to U2 (pin 5) and to the LED
    v1 = b.via("+5V", 3.5, 14.85)
    v2 = b.via("+5V", 8.6, 15.2)
    v3 = b.via("+5V", 1.68, 19.9)
    b.track("+5V", [v1, (3.3, 15.05), (3.3, 18.28), v3], W_POWER, B_Cu)
    b.track("+5V", [(3.3, 15.6), (8.2, 15.6), v2], W_POWER, B_Cu)
    # U2 pin 5 with its bypass capacitor C4 directly below the pin
    b.track("+5V", [v2, (8.6, 16.2375), (8.6, 17.6)], 0.3)
    b.track("+5V", [(0.95, 19.83), (1.02, 19.9), (2.525, 19.9)], 0.3)

    # ---- V33 -------------------------------------------------------------------
    # U1 pin 10 -> C2, and on the bottom layer around U2 to the boot pads
    b.track("V33", [(6.35, 15.2), (6.35, 13.9)], 0.25)
    v33a = b.via("V33", 6.35, 14.6)
    v33b = b.via("V33", 10.6, 19.4)
    b.track("V33", [v33a, (6.7, 14.25), (10.6, 14.25), v33b], W_SIGNAL, B_Cu)
    b.track("V33", [v33b, (11.9, 19.4)], W_SIGNAL)

    # ---- BOOT ------------------------------------------------------------------
    b.track("BOOT", [(10.57, 18.2), (10.9, 18.2), (11.1, 18.4), (11.9, 18.4)],
            W_SIGNAL)

    # ---- LED data -------------------------------------------------------------
    b.track("LED_DIN", [(1.5, 16.7), (2.75, 16.7), (2.75, 18.5),
                        (2.525, 18.725)], W_SIGNAL)

    # ---- ground: every ground pad goes to the plane on the bottom ------------
    b.track("GND", [(10.5, contact_end), (10.5, 10.3)], 0.5)
    b.via("GND", 10.5, 9.2)
    b.via("GND", 10.5, 10.3)
    # U2: two vias in line above pin 2, on a stub as wide as fits. The first
    # touches the pad; the second is 0.8 mm further up, the least that the
    # 0.5 mm hole-to-hole rule allows. There is no room beside the pad
    # (0.35 mm to the pads of pins 1 and 3) nor under the body (+5V via).
    b.track("GND", [(8.6, 12.15), (8.6, 13.9625)], 0.5)
    b.via("GND", 8.6, 12.95)
    b.via("GND", 8.6, 12.15)
    b.track("GND", [(8.6, 18.56), (7.8, 18.56)], 0.25)         # C4
    b.via("GND", 7.8, 18.56)
    b.track("GND", [(4.46, 13.9), (5.47, 13.9)], 0.25)         # C1, C2
    b.track("GND", [(4.965, 13.9), (4.965, 13.15)], 0.25)
    b.via("GND", 4.965, 13.15)
    b.track("GND", [(5.7, 16.2), (4.6, 16.2), (4.2, 16.45)], 0.25)   # U1
    b.via("GND", 4.2, 16.45)
    b.track("GND", [(0.95, 18.87), (0.95, 18.0)], 0.25)        # C3
    b.via("GND", 0.95, 18.0)
    b.track("GND", [(3.875, 18.725), (4.85, 18.725)], 0.25)    # D1
    b.via("GND", 4.85, 18.725)


def main(netlist_path, out_path):
    b = Board(netlist_path)
    board = b.board

    settings = board.GetDesignSettings()
    settings.SetBoardThickness(FromMM(THICKNESS))
    settings.SetCopperLayerCount(2)
    settings.m_MinClearance = FromMM(0.15)
    settings.m_CopperEdgeClearance = FromMM(0.3)
    settings.m_ViasMinSize = FromMM(0.5)
    settings.m_ViasMinAnnularWidth = FromMM(0.13)
    settings.SetAuxOrigin(P(0, BOARD_L))

    title = board.GetTitleBlock()
    title.SetTitle("Nodi")
    title.SetDate("2026-12-13")
    title.SetRevision("0.1")
    title.SetComment(0, "2 layers, %.1f mm, ENIG. License: CERN-OHL-P-2.0"
                     % THICKNESS)

    b.place_all()
    b.outline()
    route(b)
    zone = b.ground_plane()

    # markings
    b.text("BOOT", 11.65, 20.35, pcbnew.F_SilkS, 0.8, 0.12)
    # the name, as large as the body behind the plug takes it (the vias
    # are tented, so the silkscreen goes over them whole)
    b.text("nodi", CX, 15.95, pcbnew.B_SilkS, 4.0, 0.5, mirrored=True)
    b.text("v0.1  CERN-OHL-P", CX, 19.6, pcbnew.B_SilkS, 0.8, 0.12,
           mirrored=True)
    b.text("1.6 mm FR-4, ENIG", CX, 22.2, pcbnew.Cmts_User, 0.8, 0.12)
    b.text("plug contacts: no solder paste", CX, -1.2, pcbnew.Cmts_User,
           0.8, 0.12)

    filler = pcbnew.ZONE_FILLER(board)
    filler.Fill(board.Zones())
    if zone.GetFilledArea() <= 0:
        raise SystemExit("the ground plane did not fill")

    pcbnew.SaveBoard(out_path, board)
    print("wrote", out_path)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    main(sys.argv[1], sys.argv[2])

"""Add native PFD device quads without rebuilding or shifting existing cockpit geometry.

The xp-kit FlyByWire PFD is presented on two 768x1024 X-Plane cockpit devices at the
authored SCREEN_DU_PFDL/R locations (full resolution, on-demand redraw, pop-up). The
legacy panel-atlas PFD quads stay underneath as the fallback: these device quads are
hidden by `a380x/xp12/xpkit/pfd_devices_active` whenever the devices are unavailable.
"""
import re
from avionics_panel_layout import PFD_SCREEN_SURFACES
from build_cockpit_controls import mfd_surface_normal
from obj8_numbers import fmt as obj8_fmt  # X-Plane cannot read exponent notation

PFD_DEVICES = ('a380x.xp12.pfd.captain', 'a380x.xp12.pfd.first_officer')
PFD_CHANNELS = (19, 20)
PFD_COMMANDS = tuple(f'a380x/xp12/pfd/{side}/{action}' for side in ('captain', 'first_officer')
                     for action in ('popup', 'popout'))
PFD_DATAREFS = ('a380x/xp12/xpkit/pfd_devices_active',)
MARKER = '# A380X NATIVE PFD DEVICE QUADS V1'
# The panel frame's lower lip covers the bottom of the authored DU glass (about 1 % of the page from the
# captain's seat, more from higher eye points), hiding the PFD's flap/slat and trim rows. The visible quad
# keeps the whole 3:4 page above it: its bottom edge moves up by this fraction of the height and its width
# shrinks by the same fraction, centred. The touch quad keeps the full glass (it only opens the pop-up).
BOTTOM_INSET = 0.03
UVS = ((0, 0), (0, 1), (1, 1), (1, 0))


def screen_corners(surface, inset):
    """Quad corners as seen from the seat: bottom-left, top-left, top-right, bottom-right."""
    x0, x1, y0, z0, y1, z1 = surface
    y0, z0 = y0 + (y1 - y0) * inset, z0 + (z1 - z0) * inset
    dx = (x1 - x0) * inset / 2
    x0, x1 = x0 + dx, x1 - dx
    return ((x1, y0, z0), (x1, y1, z1), (x0, y1, z1), (x0, y0, z0))


def vertex_lines(touch, inset):
    lines = []
    for surface in PFD_SCREEN_SURFACES:
        corners = screen_corners(surface, inset)
        normal = mfd_surface_normal(corners)
        for point, uv in zip(corners, UVS):
            vertex = (*(point[i] + normal[i] * (.006 if touch else .005) for i in range(3)), *normal, *uv)
            lines.append('VT\t' + '\t'.join(f'{obj8_fmt(v)}' for v in vertex))
    return lines


def refit_screen(text):
    """Move the visible quads of a screen object augmented before BOTTOM_INSET existed (idempotent).
    Vertices are matched by value: older objects were written with fewer digits."""
    old = [[float(v) for v in line.split('\t')[1:]] for line in vertex_lines(False, 0.0)]
    new = vertex_lines(False, BOTTOM_INSET)
    lines = text.split('\n')
    hits = {}
    for n, line in enumerate(lines):
        if line.startswith('VT\t'):
            values = [float(v) for v in line.split('\t')[1:]]
            for k, ref in enumerate(old):
                if len(values) == len(ref) and all(abs(a - b) < 2e-6 for a, b in zip(values, ref)):
                    hits.setdefault(k, []).append(n)
    if sorted(hits) != list(range(len(old))) or any(len(rows) != 1 for rows in hits.values()):
        return text   # not the original full-glass quads (already refitted, or unknown): unchanged
    for k, (n,) in hits.items():
        lines[n] = new[k]
    return '\n'.join(lines)


def augment(text, touch):
    if MARKER in text:
        return text
    lines = text.splitlines()
    row = next(i for i, line in enumerate(lines) if line.startswith('POINT_COUNTS'))
    counts = list(map(int, lines[row].split()[1:]))
    vertices, indices, draws = vertex_lines(touch, 0.0 if touch else BOTTOM_INSET), [], []
    for side in range(len(PFD_SCREEN_SURFACES)):
        base = counts[0] + 4 * side
        draws.append(counts[3] + len(indices))
        indices.extend((base, base + 1, base + 2, base, base + 2, base + 3))
    lines[row] = 'POINT_COUNTS\t' + '\t'.join(map(str, (counts[0] + 8, counts[1], counts[2], counts[3] + 12)))
    at = max(i for i, line in enumerate(lines) if line.startswith('VT\t')) + 1
    lines[at:at] = vertices
    at = max(i for i, line in enumerate(lines) if re.match(r'^IDX(?:10)?\s', line)) + 1
    lines[at:at] = ['IDX\t' + str(n) for n in indices]
    lines.extend(['', MARKER, 'ATTR_manip_none', 'ATTR_no_cockpit', 'ATTR_poly_os\t2',
                  'ATTR_draw_disable' if touch else 'ATTR_draw_enable'])
    for side, device in enumerate(PFD_DEVICES):
        lines.extend(['ANIM_begin', 'ANIM_hide\t-0.5\t0.5\ta380x/xp12/xpkit/pfd_devices_active',
                      f'ATTR_cockpit_device\t{device}\t1\t{PFD_CHANNELS[side]}\t1'])
        if touch:
            lines.append(f'ATTR_manip_device\thand\t{device}\tA380X PFD - click to open/close the pop-up')
        lines.append(f'TRIS\t{draws[side]}\t6')
        if touch:
            lines.append('ATTR_manip_none')
        lines.extend(['ATTR_no_cockpit', 'ANIM_end'])
    lines.extend(['ATTR_draw_enable', 'ATTR_poly_os\t0', ''])
    if not touch:  # the visible screen object carries no manipulators at all
        lines = [line for line in lines if line != 'ATTR_manip_none']
    return '\n'.join(lines)

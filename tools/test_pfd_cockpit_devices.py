"""PFD device quads: the visible quad sits above the panel frame's lip with the 3:4 page shape kept, the
touch quad keeps the full glass, and refit_screen moves the quads of an already augmented object once.
Run: python3 -m unittest tools/test_pfd_cockpit_devices.py"""
from pathlib import Path
import math
import unittest

import pfd_cockpit_devices as pfd
from avionics_panel_layout import PFD_SCREEN_SURFACES

SCREENS = Path(__file__).resolve().parent.parent / 'output/A380X-XP12/objects/interior/cockpit-panels/a380x_mfd_screens.obj'


def size(corners):
    (bx, by, bz), (_, ty, tz), (lx, _, _), _ = corners
    return abs(bx - lx), math.hypot(ty - by, tz - bz)


class PfdQuads(unittest.TestCase):
    def test_inset_keeps_top_edge_and_shape(self):
        for surface in PFD_SCREEN_SURFACES:
            full, inset = pfd.screen_corners(surface, 0.0), pfd.screen_corners(surface, pfd.BOTTOM_INSET)
            (w0, h0), (w1, h1) = size(full), size(inset)
            self.assertAlmostEqual(w1 / h1, w0 / h0, places=9)
            self.assertAlmostEqual(h1, h0 * (1 - pfd.BOTTOM_INSET), places=9)
            self.assertEqual(inset[1][1:], full[1][1:])          # top edge height unchanged
            self.assertAlmostEqual((inset[0][0] + inset[3][0]) / 2, (full[0][0] + full[3][0]) / 2, places=12)

    def test_touch_quad_is_the_full_glass(self):
        touch = pfd.augment('POINT_COUNTS\t0\t0\t0\t0\nVT\t0\t0\t0\t0\t0\t0\t0\t0\nIDX\t0\n', True)
        self.assertTrue(all(line in touch for line in pfd.vertex_lines(True, 0.0)))
        screen = pfd.augment('POINT_COUNTS\t0\t0\t0\t0\nVT\t0\t0\t0\t0\t0\t0\t0\t0\nIDX\t0\n', False)
        self.assertTrue(all(line in screen for line in pfd.vertex_lines(False, pfd.BOTTOM_INSET)))

    @unittest.skipUnless(SCREENS.exists() and SCREENS.read_text(errors='ignore').startswith('I'), 'screen object not checked out')
    def test_refit_existing_screen_object(self):
        text = SCREENS.read_text()
        new = pfd.vertex_lines(False, pfd.BOTTOM_INSET)
        if all(line in text for line in new):            # already refitted
            self.assertEqual(pfd.refit_screen(text), text)
            return
        fitted = pfd.refit_screen(text)
        self.assertTrue(all(fitted.count(line) == 1 for line in new), 'the 8 visible PFD vertices moved')
        self.assertEqual(sum(a != b for a, b in zip(text.splitlines(), fitted.splitlines())), 8)
        self.assertEqual(len(fitted.splitlines()), len(text.splitlines()))
        self.assertEqual(pfd.refit_screen(fitted), fitted)
        self.assertEqual(pfd.augment(fitted, False), fitted)   # MARKER present: no second set of quads


if __name__ == '__main__':
    unittest.main()

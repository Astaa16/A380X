# WX on ND (weather radar)

The A380X had no weather radar picture: X-Plane exposes no radar image, and FlyByWire's ND only shows
**WXR INOP**. The port now builds the radar picture from X-Plane's own weather.

## Using it

- Press **WX** on the EFIS control panel. WX and TERR are the ND's single surveillance overlay, so WX replaces TERR
  and the other way round (a TAWS alert still pops TERR up).
- The radar needs **WXR/TAWS SYS 1 or 2** (MFD SURV CONTROLS, or the SURV panel); with SYS OFF, or X-Plane's
  weather-radar failure (`sim/operation/failures/rel_wxr_radar`), the ND shows **WXR INOP**.
- Shown in ARC and ROSE (LS / VOR / NAV), not in PLAN and not at the ZOOM (OANS) range; refreshed with the same
  scan line as terrain (a new picture every 1.1 s, revealed bottom-up).
- The radar runs in AUTO (auto tilt, auto gain, WX mode, TURB AUTO). The MFD SURV page shows that state; there are
  no manual WXR settings yet.

| Colour (solid) | Meaning |
| --- | --- |
| green | light precipitation (reflectivity ≥ 0.08) |
| yellow | moderate (≥ 0.33) |
| red | heavy (≥ 0.66) |
| magenta | turbulence in precipitation within 40 NM (X-Plane turbulence ≥ 0.4) |

## How the picture is made (`native/avionics/a380x_wxr.h`, `a380x_terrain_adapter.inc`)

- **Weather samples.** Per ND range, a 40 × 40 lattice covering 1.1 × the range around the aircraft (it follows the
  aircraft). Each node holds X-Plane's weather from `XPLMGetWeatherAtLocation` at the aircraft's altitude:
  precipitation at that altitude and at the surface, turbulence, and the three cloud layers (type, coverage, base,
  top). Nodes are sampled nearest first, at most 24 per frame within 0.3 ms, from a flight loop that runs **before
  the flight model** (the SDK's rule for that call), and each one again every 30 s.
- **Reflectivity** of a node for the radar beam at a distance (auto tilt keeps the 3.5° beam centred on the flight
  level, so its half-height is max(1500 ft, distance × tan 1.75°)):
  - precipitation at the aircraft's altitude;
  - rain falling to the ground while the beam is below the highest rain-cloud top (stratus, cumulus, CB);
  - cumulus / cumulonimbus layers the beam crosses add their convective core: coverage × (CB 1, cumulus ⅓),
    × (0.15 + 0.85 × rain): the radar sees the rain in a cell, a dry cell is faint green at most.
  Each ND cell interpolates the four nodes around it.
- **Display.** The terrain display's raster, geometry, clip, sweep and transport (`TerrDisplay` with `wx = 1`, classes
  11–14). The web ND draws it in `xp-kit-nd/terrain-layer.js` (solid, under FBW's symbols, no TERR box, WXR INOP
  cleared); the native ND draws the same raster.

Like a real radar on auto tilt, rain below the beam does not show: at FL150, stratiform rain under a 9000 ft cloud
top is below the beam beyond a few miles; it shows when the aircraft is low (climb-out, approach).

The picture follows X-Plane's weather: in real-weather mode precipitation and clouds vary from place to place
(GRIB); with uniform manual weather the radar shows uniform weather.

Diagnostics: `a380x/xp12/terrain/wxr_sample_us`, `wxr_samples_total`, `wxr_captain_coverage`,
`wxr_first_officer_coverage`.

Not modelled: manual tilt / gain / MAP (ground mapping) mode, PRED W/S (predictive windshear), weather on the VD,
radar attenuation and shadowing behind heavy cells.

Tests: `test_terrain_adapter.c` `test_wxr` (a synthetic CB and rain area: heavy echo within 0.2 NM of the storm, TURB
within 40 NM, clear air blank, SYS OFF, TERR take-over); `tools/terrain_layer_check.js` (WX classes drawn solid, no
TERR box, WXR INOP flags).

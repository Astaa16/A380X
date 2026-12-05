// SPDX-License-Identifier: GPL-3.0-or-later
// A380X-ND-VD v1 - flight-plan vertical path, aircraft trajectory and waypoints on the FlyByWire ND
// vertical display (VD). Loaded after native-bridge.js and fmgc-pwp-layer.js. In MSFS the FBW FMS publishes
// these and the bundle's VerticalDisplayCanvasMap draws them (FCOM DSC-31-20-40-20):
//  - 'a32nx_fms_vertical_target_profile' (VerticalPathCheckpoint[]: distanceFromAircraft NM, altitude ft):
//    the FMS predicted trajectory, solid green; dashed while an actual trajectory is shown;
//  - 'a32nx_fms_vertical_actual_profile': the trajectory the aircraft flies in a selected vertical mode
//    (current V/S, level-off at the FCU altitude), solid green;
//  - 'vdSymbols_L' / 'vdSymbols_R': flight-plan waypoints (green diamond + ident, TO waypoint white) at
//    distanceFromAirplane / predictedAltitude with their altitude constraint, and the pseudo waypoints.
// Here the plugin sends them in state.nav (native/avionics/a380x_xpkit_nd_data.inc): vd [[dist, alt]],
// vda [[dist, alt]], route[].vd [dist, alt, constraint met] and route[].cst [descriptor, alt1, alt2],
// pseudo (fmgc-pwp-layer.js symbols). This layer publishes them when they change (at most 4 Hz), and again
// every second like the FBW FMS: the VD canvas repaints only on new data, so a paint skipped while the IRs
// aligned, or a range change, would otherwise leave it blank or stale. Each send asks for a new capture.
(() => {
  const base = window.__a380xTrial, nd = window.__a380Nd;
  if (!base || !nd) return;
  const RESEND_MS = 250, REFRESH_MS = 1000;
  let sentStamp = null, sentAt = -Infinity, revision = 0, capturedRevision = 0, last = null;
  const finite = (value) => typeof value === 'number' && Number.isFinite(value);
  const nav = () => base.state?.nav || {};
  function points(list) {
    if (!Array.isArray(list)) return [];
    return list.filter((p) => Array.isArray(p) && finite(p[0]) && finite(p[1]))
      .map((p) => ({ distanceFromAircraft: p[0], altitude: p[1] }));
  }
  const profile = () => points(nav().vd);
  const actual = () => points(nav().vda);
  function symbols() {
    const route = Array.isArray(nav().route) ? nav().route : [], out = [];
    route.forEach((p, index) => {
      if (!p || !Array.isArray(p.vd) || !finite(p.vd[0]) || !finite(p.vd[1])) return;
      const symbol = { databaseId: 'fms-vd-' + index, ident: String(p.ident || ''), type: 8 | 4096 | (p.active ? 128 : 0),
        distanceFromAirplane: p.vd[0], predictedAltitude: p.vd[1], isAltitudeConstraintMet: p.vd[2] !== 0 };
      if (Array.isArray(p.cst) && typeof p.cst[0] === 'string' && finite(p.cst[1])) {
        symbol.altConstraint = { altitudeDescriptor: p.cst[0], altitude1: p.cst[1] };
        if (finite(p.cst[2]) && p.cst[2] !== 0) symbol.altConstraint.altitude2 = p.cst[2];
      }
      out.push(symbol);
    });
    const pwp = window.__a380NdPwp, pseudo = nav().pseudo;
    if (pwp && Array.isArray(pseudo))
      out.push(...pwp.symbols(pseudo).filter((s) => finite(s.distanceFromAirplane) && finite(s.predictedAltitude)));
    return out;
  }
  const onUpdate = nd.onUpdate;
  nd.onUpdate = function (bus, owner) {
    try {
      return onUpdate.call(this, bus, owner);
    } finally {
      const data = { target: profile(), actual: actual(), symbols: symbols() };
      const stamp = JSON.stringify(data), now = performance.now();
      if ((stamp !== sentStamp && now - sentAt >= RESEND_MS) || now - sentAt >= REFRESH_MS) {
        sentStamp = stamp; sentAt = now; revision++; last = data;
        bus.send('a32nx_fms_vertical_target_profile', data.target);
        bus.send('a32nx_fms_vertical_actual_profile', data.actual);
        bus.send('vdSymbols_L', data.symbols);
        bus.send('vdSymbols_R', data.symbols);
      }
    }
  };
  const needsSnapshot = nd.needsSnapshot;
  nd.needsSnapshot = () => {
    const changed = needsSnapshot.call(nd), resent = revision !== capturedRevision;
    capturedRevision = revision;
    return changed || resent;
  };
  window.__a380NdVd = {
    get revision() { return revision; },
    get sent() { return last ? last.target : []; },
    profile, actual, symbols,
  };
})();

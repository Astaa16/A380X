/* SPDX-License-Identifier: GPL-3.0-or-later
 * JavaScriptCore check of the web ND vertical-display layer (native/avionics/xp-kit-nd/fmgc-vd-layer.js):
 * state.nav.vd / vda / route[].vd+cst / pseudo -> 'a32nx_fms_vertical_target_profile',
 * 'a32nx_fms_vertical_actual_profile' and 'vdSymbols_L/R', sent only on change (4 Hz at most), with a
 * capture request, and re-sent every second unchanged (the VD canvas repaints only on new data).
 * Run: jsc vd_layer_check.js -- <fmgc-vd-layer.js>
 */
var g = this;
g.window = g;
var clockMs = 1000;
g.performance = {now: function () { return clockMs; }};
function check(c, message) { if (!c) throw new Error('vd layer check failed: ' + message); }
var sent = [], bridgeCalls = 0;
var bus = {send: function (topic, data) { sent.push({topic: topic, data: data}); }};
function last(topic) { for (var i = sent.length - 1; i >= 0; --i) if (sent[i].topic === topic) return sent[i].data; return undefined; }
function count(topic) { return sent.filter(function (s) { return s.topic === topic; }).length; }
g.__a380xTrial = {state: {nav: {
  vd: [[0, 2000], [12.5, 9000], [40, 34000], ['x', 1], [55, NaN]],
  vda: [[0, 2000], [6, 5000]],
  route: [{ident: 'BEHIND', active: false},
          {ident: 'ABC', active: true, vd: [12.5, 9000, 1], cst: ['-', 9000, 0]},
          {ident: 'DEF', active: false, vd: [40, 34000, 0], cst: ['B', 35000, 30000]},
          {ident: 'GHI', active: false, vd: [50, 34000, 1]}],
  pseudo: [{ident: '(DECEL)', pwp: 8, type: 131072, dist: 30, alt: 20000}, {ident: '(T/C)', pwp: 2, type: 131072, dist: 20}]}}};
g.__a380Nd = {onUpdate: function () { bridgeCalls++; }, needsSnapshot: function () { return false; }};
g.__a380NdPwp = {symbols: function (pseudo) {
  return pseudo.map(function (p, i) {
    var s = {databaseId: 'fmgc-pwp-' + i, ident: p.ident, type: p.type, typePwp: p.pwp, distanceFromAirplane: p.dist};
    if (typeof p.alt === 'number') s.predictedAltitude = p.alt;
    return s;
  });
}};
load(arguments[0]);
var nd = g.__a380Nd;
check(g.__a380NdVd, 'layer loaded');
nd.onUpdate(bus, null);
check(bridgeCalls === 1, 'the bridge update still runs');
check(sent.length === 4, 'four topics published: ' + sent.map(function (s) { return s.topic; }));
var p = last('a32nx_fms_vertical_target_profile');
check(p.length === 3 && p[0].distanceFromAircraft === 0 && p[0].altitude === 2000 && p[2].distanceFromAircraft === 40 &&
      p[2].altitude === 34000, 'target checkpoints converted, invalid points dropped: ' + JSON.stringify(p));
var a = last('a32nx_fms_vertical_actual_profile');
check(a.length === 2 && a[1].distanceFromAircraft === 6 && a[1].altitude === 5000, 'actual trajectory: ' + JSON.stringify(a));
var s = last('vdSymbols_L');
check(JSON.stringify(s) === JSON.stringify(last('vdSymbols_R')), 'same symbols for both sides');
check(s.length === 4, 'three predicted waypoints + the DECEL pseudo waypoint (T/C has no altitude): ' + JSON.stringify(s));
check(s[0].ident === 'ABC' && s[0].type === (8 | 4096 | 128) && s[0].distanceFromAirplane === 12.5 && s[0].predictedAltitude === 9000 &&
      s[0].isAltitudeConstraintMet === true && s[0].altConstraint.altitudeDescriptor === '-' && s[0].altConstraint.altitude1 === 9000 &&
      s[0].altConstraint.altitude2 === undefined, 'TO waypoint with AT OR BELOW: ' + JSON.stringify(s[0]));
check(s[1].type === (8 | 4096) && s[1].isAltitudeConstraintMet === false && s[1].altConstraint.altitude2 === 30000, 'window constraint, missed');
check(s[2].altConstraint === undefined, 'no constraint');
check(s[3].typePwp === 8 && s[3].predictedAltitude === 20000, 'pseudo waypoint');
check(nd.needsSnapshot() === true && nd.needsSnapshot() === false, 'one capture request per change');
clockMs += 500; nd.onUpdate(bus, null);
check(sent.length === 4, 'unchanged data not re-sent within a second');
clockMs += 500; nd.onUpdate(bus, null);
check(sent.length === 8 && nd.needsSnapshot() === true, 'unchanged data re-sent after a second, with a capture');
g.__a380xTrial.state.nav.vd = [[0, 2100], [12, 9000]];
clockMs += 300; nd.onUpdate(bus, null);
check(count('a32nx_fms_vertical_target_profile') === 3 && last('a32nx_fms_vertical_target_profile')[0].altitude === 2100, 'changed path sent');
g.__a380xTrial.state.nav.vda = [];
clockMs += 100; nd.onUpdate(bus, null);
check(count('a32nx_fms_vertical_actual_profile') === 3, 'a change within 250 ms of the last send waits');
clockMs += 200; nd.onUpdate(bus, null);
check(count('a32nx_fms_vertical_actual_profile') === 4 && last('a32nx_fms_vertical_actual_profile').length === 0,
      'then it is sent: managed mode, no actual trajectory (the target path is solid again)');
g.__a380xTrial.state.nav = undefined;
clockMs += 300; nd.onUpdate(bus, null);
check(last('a32nx_fms_vertical_target_profile').length === 0 && last('vdSymbols_L').length === 0, 'no plan: empty path and symbols');
var n = count('vdSymbols_L');
clockMs += 999; nd.onUpdate(bus, null);
check(count('vdSymbols_L') === n, 'no refresh before a second');
clockMs += 1; nd.onUpdate(bus, null);
check(count('vdSymbols_L') === n + 1, 'refresh after a second');
print('ND VD layer: target / actual trajectories, waypoints + constraints, pseudo waypoints, 4 Hz limit, 1 s refresh and capture requests passed');

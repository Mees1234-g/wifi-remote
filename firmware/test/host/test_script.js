// Draait het Bluetooth-script zoals op een Shelly, met echte berichten uit test_shelly.cpp.
const fs = require('fs'), vm = require('vm');
const d = JSON.parse(fs.readFileSync(process.argv[2]));
let fails = 0, checks = 0;
const check = (ok, what) => { checks++; if (!ok) { fails++; console.log('FOUT: ' + what); } };
function shelly(mac, store = {}) {
  const calls = [], st = {'switch:0': {output: true}, 'switch:1': {output: false},
    'light:0': {output: true, brightness: 80, timer_started_at: 1000, timer_duration: 600}, sys: {unixtime: 1100}};
  let cb;
  const ctx = {
    Shelly: {getDeviceInfo: () => ({mac}), call: (m, p) => calls.push([m, p]),
      getComponentStatus: (t, i) => JSON.parse(JSON.stringify(st[i === undefined ? t : t + ':' + i] || null))},
    Script: {storage: {getItem: k => k in store ? store[k] : null, setItem: (k, v) => { if (typeof v !== 'string') throw 'tekst'; store[k] = v; }}},
    BLE: {Scanner: {SCAN_RESULT: 2, INFINITE_SCAN: -1, Start: o => { if (o.window_ms > o.interval_ms / 3) throw 'window'; }, Subscribe: f => { cb = f; }}},
  };
  vm.runInNewContext(d.code, ctx);
  return {calls, store, st, hear: hex => cb(2, {advData: Buffer.from(hex, 'hex').toString('latin1')})};
}
const MAC = 'EC62608A0B0C', s = shelly(MAC), last = () => JSON.stringify(s.calls[s.calls.length - 1]);
s.hear(d.air[0]);
check(last() === '["Switch.Set",{"id":0,"on":true}]', 'aan: ' + last());
s.hear(d.air[0]);
check(s.calls.length === 1, 'zelfde bericht telt een keer');
s.hear(d.air[1]);
check(last() === '["Switch.Set",{"id":1,"on":true}]', 'omzetten: ' + last());
s.hear(d.air[0]);
check(s.calls.length === 2, 'opgenomen oud bericht geweigerd');
s.hear(d.air[2]);
check(last() === '["Light.Set",{"id":0,"on":true,"brightness":37,"toggle_after":500}]', 'dimmen met lopende timer: ' + last());
s.hear(d.air[3]);
check(last() === '["Switch.Set",{"id":0,"on":true,"toggle_after":86400}]', 'timer: ' + last());
s.st['switch:0'].output = false;
s.hear(d.air[4]);
check(s.calls.length === 4, 'timer stoppen zet een lamp die uit is niet aan');
s.hear(d.air[5]);
check(last() === '["Switch.Set",{"id":0,"on":false}]', 'uit: ' + last());
const again = shelly(MAC, s.store);
again.hear(d.air[5]);
check(!again.calls.length, 'ook na een herstart geen herhaling');
const other = shelly('EC62608A0B0D');
d.air.forEach(a => other.hear(a));
check(!other.calls.length, 'andere Shelly doet niets');
let forged = 0;
for (let i = 0; i < 24 * 8; i++) {
  const b = Buffer.from(d.air[0], 'hex');
  b[i >> 3] ^= 1 << (i & 7);
  const x = shelly(MAC);
  try { x.hear(b.toString('hex')); } catch (e) { forged++; }
  forged += x.calls.length;
}
check(!forged, 'elk gewijzigd bitje wordt geweigerd: ' + forged);
const noise = shelly(MAC);
for (let i = 0; i < 20000; i++) noise.hear(require('crypto').randomBytes(i % 32).toString('hex'));
check(!noise.calls.length, 'willekeurige berichten doen niets');
// XTEA zelf, met de bekende testwaarde
const code = d.code.replace(/let K = .*/, 'let K = [0x00010203,0x04050607,0x08090a0b,0x0c0d0e0f];') + ';R = xtea(0x41424344, 0x45464748);';
const c = {Shelly: {getDeviceInfo: () => ({mac: MAC})}, Script: {storage: {getItem: () => null}}, BLE: {Scanner: {Start() {}, Subscribe() {}}}, R: 0};
vm.runInNewContext(code, c);
check((c.R[0] >>> 0).toString(16) + (c.R[1] >>> 0).toString(16) === '497df3d072612cb5', 'XTEA-testwaarde');
console.log(checks + ' controles van het script, ' + fails + ' fout');
process.exit(fails ? 1 : 0);

#pragma once
// Script dat op de Shelly draait. @KEY@ en @LAST@ worden ingevuld bij het installeren.
// Shelly-scripts kennen geen moderne JavaScript; daarom bewust ouderwets geschreven.
static const char BLE_SCRIPT[] = R"JS(// Wifi-afstandsbediening: opdrachten via Bluetooth. Geinstalleerd vanaf de webpagina van de afstandsbediening.
let K = [@KEY@];
let last = @LAST@;
let seen = "";
let mac = Shelly.getDeviceInfo().mac;
let saved = Script.storage.getItem("n");
if (saved && JSON.parse(saved) > last) last = JSON.parse(saved);

function num(s, i) {
  return (s.charCodeAt(i) << 24) | (s.charCodeAt(i + 1) << 16) | (s.charCodeAt(i + 2) << 8) | s.charCodeAt(i + 3);
}
// XTEA, 32 ronden; geeft [a, b]
function xtea(a, b) {
  let sum = 0;
  for (let i = 0; i < 32; i++) {
    a = (a + ((((b << 4) ^ (b >>> 5)) + b) ^ (sum + K[sum & 3]))) | 0;
    sum = (sum + 0x9E3779B9) | 0;
    b = (b + ((((a << 4) ^ (a >>> 5)) + a) ^ (sum + K[(sum >>> 11) & 3]))) | 0;
  }
  return [a, b];
}
function call(kind, id, on, extra) {
  let p = {id: id, on: on};
  if (extra.brightness !== undefined) p.brightness = extra.brightness;
  if (extra.toggle_after !== undefined) p.toggle_after = extra.toggle_after;
  Shelly.call(kind + ".Set", p);
}
function act(light, id, what, value) {
  let kind = light ? "Light" : "Switch";
  let s = Shelly.getComponentStatus(light ? "light" : "switch", id);
  if (!s) return;
  if (what === 1) call(kind, id, true, {});
  if (what === 2) call(kind, id, false, {});
  if (what === 3) call(kind, id, !s.output, {});
  if (what === 4) {
    let e = {brightness: value};
    if (s.output && s.timer_duration) {
      let left = Math.round(s.timer_started_at + s.timer_duration - Shelly.getComponentStatus("sys").unixtime);
      if (left > 0) e.toggle_after = left;
    }
    call(kind, id, true, e);
  }
  if (what === 5 && s.output) call(kind, id, true, {toggle_after: value * 60});
  if (what === 6 && s.output) call(kind, id, true, {});
}
function frame(d) {
  // 12 bytes inhoud + 8 bytes handtekening
  for (let i = 0; i < 3; i++) if (d.charCodeAt(2 + i) !== parseInt(mac.slice(6 + 2 * i, 8 + 2 * i), 16)) return;
  let n = num(d, 8);
  if (n <= last) return;
  let y = xtea(num(d, 0), num(d, 4));
  let rest = (parseInt(mac.slice(0, 2), 16) << 24) | (parseInt(mac.slice(2, 4), 16) << 16) | (parseInt(mac.slice(4, 6), 16) << 8);
  y = xtea(y[0] ^ n, y[1] ^ rest);
  if (y[0] !== num(d, 12) || y[1] !== num(d, 16)) return;
  last = n;
  Script.storage.setItem("n", JSON.stringify(n));
  let c = d.charCodeAt(5);
  act((c & 128) !== 0, (c >> 3) & 15, c & 7, (d.charCodeAt(6) << 8) | d.charCodeAt(7));
}
function scan(ev, r) {
  if (ev !== BLE.Scanner.SCAN_RESULT || !r || !r.advData) return;
  let a = r.advData;
  if (a.length < 24 || a === seen) return;
  for (let i = 0; i + 23 < a.length; i += a.charCodeAt(i) + 1) {
    if (a.charCodeAt(i) === 23 && num(a, i + 1) === -170 && a.charCodeAt(i + 5) === 1) {
      seen = a;
      frame(a.slice(i + 4, i + 24));
      return;
    }
    if (a.charCodeAt(i) === 0) return;
  }
}
BLE.Scanner.Start({duration_ms: BLE.Scanner.INFINITE_SCAN, active: false, interval_ms: 320, window_ms: 100});
BLE.Scanner.Subscribe(scan);
)JS";

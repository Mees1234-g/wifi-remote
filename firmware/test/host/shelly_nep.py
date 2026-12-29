"""Nagemaakte Shelly's en VEXON voor de test: elk op een eigen 127.0.0.x-adres, poort 18080.

Gedraagt zich zoals de documentatie van Shelly beschrijft (Gen1 met Basic, Gen2 met digest SHA-256).
"""
import base64, hashlib, json, sys, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit

PORT = 18080
sha = lambda s: hashlib.sha256(s.encode()).hexdigest()


class Shelly:
    def __init__(self, mac, gen=1, model="SHDM-2", light=True, n=1, pw="", quirk=""):
        self.mac, self.gen, self.model, self.light, self.pw, self.quirk = mac, gen, model, light, pw, quirk
        self.out = [dict(on=False, bright=50, start=0.0, len=0) for _ in range(n)]
        self.log, self.nonces = [], set()
        self.scripts, self.ap, self.sta1 = {}, dict(ssid=f"Shelly{model}-{mac}", is_open=True, enable=False), {}

    def tick(self):
        for o in self.out:
            if o["len"] and time.time() >= o["start"] + o["len"]:
                o["on"], o["len"] = not o["on"], 0

    def set(self, o, on=None, bright=None, timer=None):
        if on is not None:
            o["on"] = not o["on"] if on == "toggle" else on
            if self.quirk != "timer_blijft" or timer is not None:
                o["len"], o["start"] = int(timer or 0), time.time()
        if bright is not None:
            o["bright"] = int(bright)

    def state1(self, o):
        left = max(0, int(o["start"] + o["len"] - time.time())) if o["len"] else 0
        s = dict(ison=o["on"], source="http", has_timer=bool(o["len"]), timer_started=int(o["start"]),
                 timer_duration=o["len"], timer_remaining=left)
        if self.light:
            s.update(mode="white", brightness=o["bright"], transition=0)
        return s

    def state2(self, i, o):
        s = dict(id=i, source="http", output=o["on"])
        if self.light:
            s["brightness"] = o["bright"]
        if o["len"]:
            s.update(timer_started_at=round(o["start"], 2), timer_duration=o["len"])
        return s


class Vexon:
    """De API van VEXON 19.x voor zover de afstandsbediening die gebruikt. Hier zonder TLS."""
    def __init__(self):
        self.log, self.token, self.up = [], "tok-123", True
        self.devs = [dict(id="A4CF12F45B2C", naam="Eettafel", online=True, soort="schakelaar", uitgangen=[dict(aan=False, helderheid=40, vermogen_w=0.0)],
                          metingen=[dict(sleutel=f"m{i}", naam="Meting" * 4, waarde=i, eenheid="W") for i in range(200)]),
                     dict(id="EC62608A0B0C", naam="Meterkast", online=True, uitgangen=[dict(aan=False, helderheid=None) for _ in range(3)], metingen=[]),
                     dict(id="esp_puls", naam="Pulsen", online=False, uitgangen=[dict(aan=False, helderheid=None)], uitgang_namen=["Poort"], metingen=[]),
                     dict(id="VEXON-ENERGIE", naam="Energie", online=True, uitgangen=[], metingen=[])]

    def get(self, h, path):
        if path == "/log": return h.reply(200, self.log)
        if path == "/uit": self.up = False; return h.reply(200, {})
        if path == "/aan": self.up = True; return h.reply(200, {})
        if path == "/intrekken": self.token = "anders"; return h.reply(200, {})
        if not self.up: h.close_connection = True; return
        if path == "/vexon-ca.crt":
            b = b"-----BEGIN CERTIFICATE-----\n" + base64.encodebytes(b"\x30\x82" + bytes(range(256))) + b"-----END CERTIFICATE-----\n"
            h.send_response(200); h.send_header("Content-Length", str(len(b))); h.end_headers(); h.wfile.write(b); return
        if h.headers.get("Authorization") != "Bearer " + self.token: return h.reply(401, dict(ok=False, fout="Niet ingelogd."))
        h.reply(200, self.devs) if path == "/api/apparaten" else h.reply(404, {})

    def post(self, h, q):
        if not self.up: h.close_connection = True; return
        if h.headers.get("X-VEXON") != "1": return h.reply(403, {})
        if h.path == "/api/scherm/koppel":
            if q != dict(code="12345678", soort="app"): return h.reply(401, dict(ok=False, fout="Deze code klopt niet."))
            return h.reply(200, dict(ok=True, token=self.token, wie={}))
        if h.headers.get("Authorization") != "Bearer " + self.token: return h.reply(401, {})
        _, _, _, dev, _, k, doe = h.path.split("/")
        self.log.append([dev, k, q])
        d = next((d for d in self.devs if d["id"] == dev), None)
        if not d or doe != "zet": return h.reply(404, {})
        o = d["uitgangen"][int(k)]
        if "aan" in q: o["aan"] = q["aan"]
        if "helderheid" in q: o["helderheid"] = q["helderheid"]
        h.reply(200, dict(ok=True, apparaat=d))


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a): pass

    def reply(self, code, data, extra=()):
        body = json.dumps(data).encode()
        self.send_response(code)
        for k, v in extra: self.send_header(k, v)
        if len(body) > 300:                          # grote antwoorden in stukjes
            self.send_header("Transfer-Encoding", "chunked")
            self.end_headers()
            for i in range(0, len(body), 97):
                part = body[i:i + 97]
                self.wfile.write(b"%x\r\n%s\r\n" % (len(part), part))
            self.wfile.write(b"0\r\n\r\n")
        else:
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

    def do_POST(self):
        s = SHELLYS[self.server.server_address[0]]
        q = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        if isinstance(s, Vexon): return s.post(self, q)
        if s.gen == 1 or not self.allowed(s): return s.gen == 1 and self.reply(404, {})
        m = self.path.removeprefix("/rpc/")
        s.log.append(m)
        no = lambda: self.reply(500, dict(code=-105, message="nee"))
        if m == "Script.List":
            return self.reply(200, dict(scripts=[dict(id=i, name=x["name"], enable=x["enable"], running=x["running"]) for i, x in s.scripts.items()]))
        if m == "Script.Create":
            i = len(s.scripts) + 1
            s.scripts[i] = dict(name=q["name"], code="", enable=False, running=False)
            return self.reply(200, dict(id=i))
        if m == "BLE.SetConfig": return self.reply(200, dict(restart_required=False))
        if m.startswith("Script."):
            x = s.scripts.get(q["id"])
            if not x: return no()
            if m == "Script.Stop": x["running"] = False
            elif m == "Script.Delete": del s.scripts[q["id"]]
            elif m == "Script.PutCode":
                if x["running"] or len(q["code"]) > 1024: return no()
                x["code"] = (x["code"] if q.get("append") else "") + q["code"]
                return self.reply(200, dict(len=len(x["code"])))
            elif m == "Script.SetConfig": x["enable"] = q["config"]["enable"]
            elif m == "Script.Start": x["running"] = bool(x["code"])
            elif m == "Script.GetStatus": return self.reply(200, dict(id=q["id"], running=x["running"]))
            return self.reply(200, None)
        if m == "Wifi.SetConfig":
            ap = q["config"]["ap"]
            if not ap["is_open"] and len(ap["pass"]) < 8: return no()
            s.ap.update(ap)
            return self.reply(200, dict(restart_required=False))
        if m == "Wifi.GetConfig": return self.reply(200, dict(ap={k: v for k, v in s.ap.items() if k != "pass"}, sta={}))
        self.reply(404, {})

    def allowed(self, s):
        if not s.pw: return True
        auth = self.headers.get("Authorization", "")
        if s.gen == 1:
            if auth == "Basic " + base64.b64encode(f"admin:{s.pw}".encode()).decode(): return True
            self.reply(401, {}, [("WWW-Authenticate", 'Basic realm="shelly"')])
            return False
        realm = "shellypro3-" + s.mac.lower()
        if auth.startswith("Digest "):
            f = dict(p.strip().split("=", 1) for p in auth[7:].split(", "))
            f = {k: v.strip('"') for k, v in f.items()}
            want = sha(":".join([sha(f"admin:{realm}:{s.pw}"), f["nonce"], f["nc"], f["cnonce"], "auth",
                                 sha(self.command + ":" + self.path)]))
            if f["nonce"] in s.nonces and f["uri"] == self.path and f["response"] == want and f["realm"] == realm:
                return True
        nonce = base64.b64encode(str(time.time_ns()).encode()).decode()
        s.nonces.add(nonce)
        self.reply(401, {}, [("WWW-Authenticate",
                              f'Digest qop="auth", realm="{realm}", nonce="{nonce}", algorithm=SHA-256')])
        return False

    def do_GET(self):
        s = SHELLYS[self.server.server_address[0]]
        url = urlsplit(self.path)
        if isinstance(s, Vexon): return s.get(self, url.path)
        if url.path == "/staat":
            return self.reply(200, dict(scripts=s.scripts, ap=s.ap, sta1=s.sta1, out=s.out))
        q = {k: v[0] for k, v in parse_qs(url.query).items()}
        if url.path == "/log":
            return self.reply(200, s.log)
        if url.path == "/reset":
            s.log.clear(); return self.reply(200, {})
        if s.quirk == "https":
            return self.reply(308, {}, [("Location", "https://x" + self.path)])
        if url.path == "/shelly":
            s.log.append(("identify", bool(self.headers.get("Authorization"))))
            return self.reply(200, dict(type=s.model, mac=s.mac, auth=bool(s.pw)) if s.gen == 1 else
                              dict(id="shelly-" + s.mac.lower(), mac=s.mac, gen=s.gen, app=s.model, auth_en=bool(s.pw)))
        if not self.allowed(s): return
        s.tick()
        p = url.path.strip("/").split("/")
        if len(q) and "GetStatus" not in url.path: s.log.append(self.path)
        if s.gen == 1:
            if p == ["settings", "sta1"]:
                s.sta1 = dict(enabled=q["enabled"] == "true", ssid=q["ssid"], key=q["key"])
                return self.reply(200, dict(enabled=True, ssid=q["ssid"], ipv4_method="dhcp"))
            if p == ["settings"]:
                kind = "lights" if s.light else "relays"
                return self.reply(200, dict(device=dict(type=s.model, mac=s.mac), name="Kast " + "é" * 3, mode="white",
                    vulling="x" * 6000, **{kind: [dict(name=None if i else "Eettafel", ison=o["on"]) for i, o in enumerate(s.out)]}))
            if p[0] == ("light" if s.light else "relay"):
                o = s.out[int(p[1])]
                if "turn" in q or "brightness" in q:
                    t = q.get("turn")
                    s.set(o, None if t is None else "toggle" if t == "toggle" else t == "on", q.get("brightness"), q.get("timer"))
                return self.reply(200, s.state1(o))
        elif p[0] == "rpc":
            kind = "Light" if s.light else "Switch"
            if p[1] == "Shelly.GetConfig":
                c = {f"{kind.lower()}:{i}": dict(id=i, name=None if i else "Tuin") for i in range(len(s.out))}
                return self.reply(200, dict(ble={}, sys=dict(device=dict(name="Meterkast", mac=s.mac)), wifi=dict(v="x" * 5000), **c))
            name, method = p[1].split(".")
            if name == kind and int(q["id"]) < len(s.out):
                o = s.out[int(q["id"])]
                if method == "GetStatus": return self.reply(200, s.state2(int(q["id"]), o))
                was = o["on"]
                if method == "Toggle": s.set(o, "toggle")
                elif method == "Set":
                    if "toggle_after" in q and "on" not in q: return self.reply(500, dict(code=-103))
                    s.set(o, {"true": True, "false": False, None: None}[q.get("on")], q.get("brightness"), q.get("toggle_after"))
                return self.reply(200, None if s.light else dict(was_on=was))
        self.reply(404, {})


SHELLYS = {
    "127.0.0.11": Shelly("A4CF12F45B2C"),                                                # Dimmer 2
    "127.0.0.12": Shelly("A4CF12F45B2D", pw="gehéim #1"),                                # Dimmer 2 met wachtwoord
    "127.0.0.13": Shelly("EC62608A0B0C", 2, "Pro3", light=False, n=3, pw="Zeer:Geheim"),  # Pro 3 met wachtwoord
    "127.0.0.14": Shelly("80646FDDEE01", 2, "Plus010V"),                                 # dimmer Gen2
    "127.0.0.15": Shelly("80646FDDEE02", 3, "PlugSG3", light=False, quirk="https"),
    "127.0.0.16": Shelly("A4CF12F45B2E", quirk="timer_blijft"),
    "127.0.0.17": Shelly("A4CF12000099"),                                                # andere Shelly
    "127.0.0.18": Shelly("A4CF12F45B2F"),                                                # verhuist hierheen
}

# Dezelfde Shelly's op het netwerk van de hoofd-Shelly (Pro 3 = .1)
SHELLYS["127.0.1.1"] = SHELLYS["127.0.0.13"]
SHELLYS["127.0.1.3"] = SHELLYS["127.0.0.12"]
SHELLYS["127.0.1.4"] = SHELLYS["127.0.0.11"]
SHELLYS["127.0.0.21"] = Vexon()

if __name__ == "__main__":
    threading.Thread(target=ThreadingHTTPServer(("127.0.0.21", 18443), Handler).serve_forever, daemon=True).start()
    for ip in SHELLYS:
        threading.Thread(target=ThreadingHTTPServer((ip, PORT), Handler).serve_forever, daemon=True).start()
    print("klaar", flush=True)
    sys.stdin.read()

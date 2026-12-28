#!/usr/bin/env python3
"""Homing test for the Uppity Spinner periscope: homes at the top, today's homing against the gentle finish, filmed from above.

The board only knows where the rotary MOTOR stopped; play lets the HEAD sit somewhere else. So a phone
films the head from above and the angle is measured from the video afterwards.

THIS TEST NEVER LOWERS THE MAST. The version of 2026-12-28 did, steered by a guess about which way the
head turns, and caught the head under the lifter frame. Now the mast must already be at the top, only
turns and homes can be sent (ALLOWED below refuses anything else), and the test stops at once if the
top switch opens. It changes one setting, SOFTHOME (the gentle finish, on or off), and leaves it
off, as it was, at the end.

Runs a small page on this Mac only (127.0.0.1) and talks to the board over USB. Standard library only.
"""
import argparse, glob, json, os, random, re, secrets, select, signal, socketserver, subprocess, sys, termios, threading, time, tty, webbrowser
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

STILL_S = float(os.environ.get("HOMING_TEST_STILL", "3"))                # the head rests this long after each home, for the camera
# Everything this test may ever send. No :PP, no :PH, no settings, no override.
ALLOWED = re.compile(r"#PSTATUS|#PCONFIG|#PSTATE|#PRESUME|:PX|(:PA\d+:PW1|:PR-?\d+:PW3)?:PA0|#PSOFTHOME[01]")
MODES = [(0, "as now"), (1, "gentle")]
MIN_SAFE_SPIN = 886          # measured on Todd's droid with the dome on, 2026-10-24
PLAY_MOVES = [("stay", "no turn first", ""),
              ("near+", "a short turn, one way", ":PA45"), ("near-", "a short turn, the other way", ":PA315"),
              ("quarter+", "a quarter turn, one way", ":PA90"), ("quarter-", "a quarter turn, the other way", ":PA270"),
              ("half", "a half turn", ":PA180"),
              ("spin+", "a fast spin, one way", ":PR75"), ("spin-", "a fast spin, the other way", ":PR-75")]
# Lines that end the test at once. (SPIN ABORTED CANCEL is how every spin ends, so it is not here.)
TROUBLE = re.compile(r"REFUSED|CLAMPED|ESTOP LATCHED|FAULT mask=\S+ set|STALLED|SEQ (abort|cleared|replaced)|INVALID|\bBOOT\b|rst:0x|"
                     r"Brownout|Guru|TIMEOUT|HOME (FAILED|ABORTED|TIMEOUT)|LIMIT TOP released|LIMIT BOTTOM made|CREEP START|SEEK START")
TPR = 1185.0


def build_plan(reps, seed):
    """Every kind of lead-in, `reps` times each, in a mixed order."""
    plan = [{"kind": k, "words": w, "turn": t, "soft": p} for p, _ in MODES for _ in range(reps) for k, w, t in PLAY_MOVES]
    random.Random(seed).shuffle(plan)
    return plan


def chain(d):
    return (d["turn"] + (":PW3" if d["turn"].startswith(":PR") else ":PW1") if d["turn"] else "") + ":PA0"


def chime():
    """Marks the start of each still moment in the video's sound, so it can be matched to the log."""
    try: subprocess.Popen(["afplay", "/System/Library/Sounds/Glass.aiff"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    except OSError: pass


class Board:
    def __init__(self, port, logpath):
        self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)      # opened as Droid Bench opens it (no board restart)
        tty.setraw(self.fd)
        a = termios.tcgetattr(self.fd); a[2] |= termios.CLOCAL | termios.CREAD; a[4] = a[5] = termios.B115200
        termios.tcsetattr(self.fd, termios.TCSANOW, a)
        self.log = open(logpath, "a", encoding="utf-8"); self.lines = []; self.cv = threading.Condition(); self.dead = None
        self.note("Homing test opened %s (%s)" % (port, datetime.now().isoformat(timespec="seconds")))
        threading.Thread(target=self._read, daemon=True).start()

    def note(self, text): self._add("## " + text)

    def _add(self, text):
        with self.cv:
            self.lines.append(text); self.log.write(text + "\n"); self.log.flush(); self.cv.notify_all()

    def _read(self):
        part = ""
        try:
            while True:
                r, _, _ = select.select([self.fd], [], [], 0.25)
                if not r: continue
                data = os.read(self.fd, 4096)
                if not data: time.sleep(0.05); continue
                part += data.decode("utf-8", "replace"); bits = re.split(r"\r\n|\n|\r", part); part = bits.pop()
                for b in bits: self._add(b)
        except OSError as e:
            self.dead = "The board's USB connection dropped (%s)." % e.strerror
            self._add("## " + self.dead)

    def send(self, line):
        if not ALLOWED.fullmatch(line): raise RuntimeError("this test may not send " + line)
        self._add(">> " + line); os.write(self.fd, (line + "\n").encode())

    def mark(self):
        with self.cv: return len(self.lines)

    def since(self, mark):
        with self.cv: return self.lines[mark:]

    def wait(self, pattern, mark, timeout):
        end = time.time() + timeout; rx = re.compile(pattern)
        with self.cv:
            while True:
                for l in self.lines[mark:]:
                    if not l.startswith((">>", "##")) and rx.search(l): return l
                left = end - time.time()
                if left <= 0 or self.dead: return None
                self.cv.wait(min(left, 0.5))


def fold(x): return round((x + TPR / 2) % TPR - TPR / 2)


def measure(lines):
    """What the board's own log says about the home in these lines (counts are motor ticks, 3.3 = 1 degree)."""
    # The first turn after power-up runs a home of its own, so describe the last home, the one the head rests on.
    m = {"homes": sum(" HOME DONE" in l for l in lines)}; phase = 0; closes = {}; phases = []
    lines = lines[max([k for k, l in enumerate(lines) if " HOME START" in l] or [0]):]
    for l in lines:
        s = re.sub(r"^t=[\d.]+ ", "", l)
        g = re.match(r"HOME phase (\d+) at (-?\d+)", s)
        if g: phase = int(g[1]); phases.append((phase, int(g[2])))
        g = re.match(r"HOME SWITCH closed at (-?\d+)", s)
        if g: closes[phase] = int(g[1])
        g = re.match(r"HOME EDGE enter=(-?\d+) exit=(-?\d+)", s)
        if g: m["arc"] = abs(int(g[2]) - int(g[1]))
        g = re.search(r"rest contact (yes|no)", s)
        if g: m["contact"] = g[1]
    if phases:
        m["start"] = phases[0][1]; m["final"] = phases[-1][1]; m["tries"] = sum(p == 12 for p, _ in phases)
        if 10 in closes: m["past_switch"] = m["final"] - closes[10]          # how far past the switch closing the motor stopped
        walk = [t for p, t in phases if p == 13]
        if walk: m["walked"] = abs(m["final"] - walk[-1])
    return m


class Test:
    def __init__(self, args):
        self.a = args; stamp = datetime.now().strftime("%Y-%m-%d_%H%M%S")
        os.makedirs(args.out, exist_ok=True)
        self.base = os.path.join(args.out, stamp + "_homing-test")
        self.plan = build_plan(args.reps, args.seed); self.homes = []; self.i = 0
        self.state = "connecting"; self.msg = ""; self.board = None; self.lock = threading.RLock(); self.info = {}; self.finished = threading.Event()

    # ---- helpers
    def set(self, state, msg=""):
        with self.lock:
            if self.state != "stopped": self.state, self.msg = state, msg       # stopped is final: no later step may undo it

    def send_live(self, line):
        """Send a line that lets the periscope move, unless Stop came first. Stop takes the same lock."""
        with self.lock:
            if self.state == "stopped": return False
            self.board.send(line); return True

    def view(self):
        with self.lock:
            return {"state": self.state, "msg": self.msg, "n": self.i + 1, "total": len(self.plan) + 1, "info": self.info,
                    "done": len([h for h in self.homes if "final" in h]), "summary": self.summary() if self.state in ("done", "stopped") else None}

    def save(self):
        with open(self.base + ".json", "w", encoding="utf-8") as f:
            json.dump({"plan": self.plan, "info": self.info, "homes": self.homes, "state": self.state, "message": self.msg}, f, indent=1)

    def stop(self, msg, estop=True):
        with self.lock: self._stop(msg, estop)

    def _stop(self, msg, estop):
        if self.state == "stopped": return
        if estop and self.board and not self.board.dead:
            try: self.board.send(":PX")
            except OSError: pass
        self.set("stopped", msg); self.save()

    # ---- steps
    def connect(self):
        port = self.a.port
        if not port:
            c = [p for k in ("wchusbserial", "usbserial", "SLAB", "usbmodem") for p in sorted(glob.glob("/dev/cu.*%s*" % k))]
            if not c: return self.set("blocked", "I can't find the periscope board. Plug in its USB cable, then press Check again.")
            port = c[0]
        try:
            if not self.board or self.board.dead: self.board = Board(port, self.base + ".txt")
            self.check()
        except OSError as e: self.set("blocked", "The USB port would not open (%s). Close anything else using it, then press Check again." % e.strerror)

    def check(self):
        b = self.board; m = b.mark()
        for q in ("#PSTATUS", "#PCONFIG", "#PSTATE"): b.send(q); time.sleep(0.6)
        b.wait(r"^SEQ=", m, 4); t = "\n".join(b.since(m))
        def g(p, d=None):
            x = re.search(p, t, re.M); return x[1] if x else d
        i = {"version": g(r"^VERSION=(.+)"), "offset": g(r"^#PHOMEOFFSET=(-?\d+)"), "safespin": g(r"^#PSAFESPIN=(\d+)"),
             "soft": g(r"^#PSOFTHOME=(\d)"), "takeup": g(r"^#PTAKEUP=(\d+)"), "top": g(r"^LIMITS=.*top:(\d)"), "home": g(r"^LIMITS=.*home:(\d)"), "faults": g(r"faults=(0x\w+)"), "estop": g(r"estop=(\d)"), "random": g(r"^SEQ=.*random=(\w+)"), "state": g(r"^STATE=(\w+)")}
        self.info = i
        if not i["state"] or not i["safespin"]: why = "The board is not answering. Is it powered?"
        elif int(i["safespin"]) < MIN_SAFE_SPIN: why = "The safe-spin height on the board is %s, lower than the %d measured on your droid. Tell Claude before running this." % (i["safespin"], MIN_SAFE_SPIN)
        elif i["soft"] is None: why = "This firmware does not have the gentle finish yet. Install 4.0.0-beta.3-test5 first (the step before this one), then press Check again."
        elif i["soft"] != "0": why = "The gentle finish is already on. Tell Claude before running this."
        elif i["takeup"] is not None: why = "The board still has the unsafe trial build. Install 4.0.0-beta.3-test5 first (the step before this one), then press Check again."
        elif i["faults"] != "0x0": why = "The board reports a fault (%s). Clear it first, then press Check again." % i["faults"]
        elif i["estop"] == "1": return self.set("latched", "The E-STOP is on. If the droid is clear, release it.")
        elif i["random"] != "off": why = "Random mode is running. Stop it from the periscope page, then press Check again."
        elif i["state"] != "IDLE": why = "The board is busy (%s). Wait for it to stop, then press Check again." % i["state"]
        elif i["top"] != "1": why = "The mast must already be at the very top. Raise it from the periscope page while you watch it, then press Check again. This test will not raise or lower it for you."
        else: return self.set("ready")
        self.set("blocked", why)

    def release(self, then):
        m = self.board.mark()
        if not self.send_live("#PRESUME"): return
        if not self.board.wait(r"ESTOP released|ESTOP=(released|not_latched)", m, 3): return self.stop("The E-STOP would not release.")
        then()

    def mode(self, p):
        m = self.board.mark()
        if not self.send_live("#PSOFTHOME%d" % p): return False
        if self.board.wait(r"^#PSOFTHOME=%d\b" % p, m, 4): return True
        self.stop("The board did not accept the setting."); return False

    def put_back(self):
        """However the test ended, the board leaves as it came: the gentle finish off."""
        if not self.board or self.board.dead or not self.homes: return None
        m = self.board.mark(); self.board.send("#PSOFTHOME0"); return bool(self.board.wait(r"^#PSOFTHOME=0\b", m, 4))

    def go(self):
        # one more of today's homes at the end, so the board is left properly homed
        for self.i, step in enumerate(self.plan + [{"kind": "last", "words": "one last home", "turn": "", "soft": 0}]):
            d = dict(step); self.homes.append(d); self.set("moving", d["words"])
            if not self.mode(d["soft"]): return
            b = self.board; m = b.mark(); b.note("HOME %d: %s, %s" % (self.i + 1, d["kind"], "gentle" if d["soft"] else "as now"))
            if not self.send_live(chain(d)): return
            end = time.time() + 60; ok = False
            while time.time() < end and self.state == "moving" and not b.dead:
                new = [l for l in b.since(m) if not l.startswith((">>", "##"))]
                bad = next((l for l in new if TROUBLE.search(l)), None)
                if bad: d["trouble"] = bad; return self.stop("The board stopped, or reported something this test does not allow: " + bad, "ESTOP LATCHED" not in bad)
                q = max([k for k, l in enumerate(new) if l.startswith("QUEUED=HOME")] or [len(new)])
                if any(" HOME DONE" in l for l in new[q:]): ok = True; break
                time.sleep(0.05)
            if self.state != "moving": return
            if b.dead: return self.stop(b.dead, False)
            if not ok: return self.stop("A home took longer than a minute.")
            time.sleep(0.7)
            b.note("STILL %d at %s" % (self.i + 1, datetime.now().isoformat(timespec="milliseconds"))); d["still_at"] = time.time(); chime()
            self.set("still"); q = b.mark(); b.send("#PSTATE"); l = b.wait(r"^LIMITS=", q, 2) or ""
            d["switch_closed"] = "home:1" in l; d.update(measure(b.since(m))); self.save()
            if "top:1" not in l: return self.stop("The mast is not at the top any more.")
            while time.time() < d["still_at"] + STILL_S and self.state == "still": time.sleep(0.05)
            if self.state != "still": return
        self.set("done"); self.save()

    def act(self, a):
        with self.lock:
            s = self.state
            if a == "stop":
                if s not in ("done", "stopped"): self.stop("You pressed Stop.")
                return
            if a == "quit": self.finished.set(); return
            if a == "check" and s == "blocked": self.set("connecting"); go = self.connect
            elif a == "release" and s == "latched": self.set("connecting"); go = lambda: self.release(self.check)
            elif a == "start" and s == "ready": self.set("moving"); go = self.go
            else: return
        threading.Thread(target=self.guard, args=(go,), daemon=True).start()

    def guard(self, fn):
        try: fn()
        except Exception as e: self.stop("The test tripped over itself (%s: %s)." % (type(e).__name__, e))

    # ---- what it means
    def summary(self):
        done = [h for h in self.homes if "final" in h]
        if not done: return ["No homes were run."]
        past = [h["past_switch"] for h in done if "past_switch" in h]; out = ["%d of %d homes done.%s" % (len(done), len(self.plan) + 1, " The mast stayed at the top." if self.state == "done" else "")]
        if past: out.append("The motor stopped %d to %d ticks past the switch (3 ticks is about 1 degree)." % (min(map(abs, past)), max(map(abs, past))))
        out.append("The home switch was closed after %d of them." % sum(h["switch_closed"] for h in done))
        return out + ["Where the head really ended up is in your video."]


PAGE = r"""<!DOCTYPE html><meta charset=utf-8><title>Periscope homing test</title><meta name=viewport content="width=device-width">
<style>:root{color-scheme:light}body{font:19px/1.45 -apple-system,sans-serif;margin:0;background:#f3f5f8;color:#16202c}
main{max-width:760px;margin:0 auto;padding:28px 22px 110px}h1{font-size:32px;line-height:1.2;margin:.3em 0}.sub{color:#51606f;font-size:16px}
.row{display:flex;gap:14px;margin:26px 0;flex-wrap:wrap}button{font:600 20px -apple-system,sans-serif;border:0;border-radius:14px;padding:22px 18px;flex:1 1 180px;background:#dfe6ee;color:#16202c;cursor:pointer}
button.go{background:#1a5fb4;color:#fff}button.good{background:#1f7a45;color:#fff}button:focus-visible{outline:4px solid #f2a900}
#stop{position:fixed;left:0;right:0;bottom:0;border-radius:0;background:#c01c28;color:#fff;width:100%}small{display:block;font-weight:400;font-size:15px}
.dots i{display:inline-block;width:15px;height:15px;border-radius:50%;margin:0 5px 5px 0;background:#cfd8e2}.dots .ok{background:#1f7a45}.dots .cw,.dots .ccw{background:#d9480f}
.warn{background:#fff3cd;border-left:6px solid #f2a900;padding:12px 16px;border-radius:6px}</style>
<main><div class=sub id=top></div><div class=dots id=dots></div><div id=m aria-live=polite></div></main><button id=stop>STOP (space bar)</button>
<script>
const T="__TOKEN__",$=i=>document.getElementById(i);let last="",v={};
const act=a=>fetch("/act",{method:"POST",headers:{"X-Token":T},body:a}).then(poll);
const esc=s=>String(s??"").replace(/[&<>]/g,c=>({"&":"&amp;","<":"&lt;",">":"&gt;"}[c]));
const B=(a,t,s,c)=>`<button data-a="${a}" class="${c||""}">${t}<small>${s||""}</small></button>`;
const S={
connecting:v=>`<h1>Checking the board...</h1>`,
blocked:v=>`<h1>Not ready yet</h1><p>${esc(v.msg)}</p><div class=row>${B("check","Check again","","go")}</div>`,
latched:v=>`<h1>The E-STOP is on</h1><p>${esc(v.msg)}</p><div class=row>${B("release","Release it","","go")}</div>`,
ready:v=>`<h1>Ready. Start your video first</h1><p>The head turns and comes home ${v.total} times, half of them with a new gentle finish, about 6 minutes. It stops for 3 seconds after each one, with a chime.</p>
<ul><li>Phone straight above the head, looking straight down, with the whole head <b>and</b> the blue frame in view.<li>Propped up is best. If you hold it, keep it as steady as you can.<li>Mac sound on, so the video hears the chimes.<li>Start recording, <b>then</b> press Start. Keep recording to the end.</ul>
<p class=warn>The mast stays at the top the whole time. This test never lowers it. Keep hands and phone clear of the head, because it turns.</p><div class=row>${B("start","I'm recording. Start","the head starts turning right away","go")}</div>`,
moving:v=>`<h1>Turning and homing</h1><p>${v.n} of ${v.total}${v.msg?": "+esc(v.msg):""}. Hands clear.</p>`,
still:v=>`<h1>Hold still</h1><p>${v.n} of ${v.total}. The head is resting for the camera.</p>`,
done:v=>`<h1>All done. Stop the video</h1>${sum(v)}<div class=row>${B("quit","Finish","go back to Droid Bench","go")}</div>`,
stopped:v=>`<h1>Stopped</h1><p>${esc(v.msg)}</p><p class=warn>The E-STOP may still be on. Release it from the periscope page when the droid is clear.</p>${sum(v)}<div class=row>${B("quit","Finish","what you did so far is saved","go")}</div>`};
const sum=v=>"<ul>"+(v.summary||[]).map(x=>`<li>${esc(x)}`).join("")+"</ul>";
async function poll(){try{v=await(await fetch("/view",{headers:{"X-Token":T}})).json()}catch(e){$("m").innerHTML="<h1>The test has closed</h1><p>You can close this page.</p>";$("stop").hidden=true;last="";return}
const k=JSON.stringify(v);if(k==last)return;last=k;$("m").innerHTML=S[v.state](v);$("top").textContent=v.info.version?`Firmware ${v.info.version}, home offset ${v.info.offset}`:"";
$("dots").innerHTML=v.state=="moving"||v.state=="still"?Array.from({length:v.total},(_,i)=>`<i class="${i<v.done?"ok":""}"></i>`).join(""):"";$("stop").hidden=!["moving","still"].includes(v.state)}
document.onclick=e=>{const b=e.target.closest("button");if(b)act(b.id=="stop"?"stop":b.dataset.a)};
document.onkeydown=e=>{if(e.repeat)return;if(e.code=="Space"&&!$("stop").hidden){e.preventDefault();act("stop")}};
setInterval(poll,300);poll()</script>"""


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description="Periscope homing test")
    ap.add_argument("--port"); ap.add_argument("--reps", type=int, default=2); ap.add_argument("--seed", type=int, default=20261228)
    ap.add_argument("--out", default=os.path.join(here, "results")); ap.add_argument("--web-port", type=int, default=0); ap.add_argument("--no-open", action="store_true")
    a = ap.parse_args(); test = Test(a); token = secrets.token_urlsafe(18)

    class H(BaseHTTPRequestHandler):
        def log_message(self, *_): pass
        def reply(self, code, body, kind="application/json"):
            body = body if isinstance(body, bytes) else body.encode()
            self.send_response(code); self.send_header("Content-Type", kind + "; charset=utf-8"); self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store"); self.end_headers(); self.wfile.write(body)
        def ok(self): return self.headers.get("X-Token") == token and (self.headers.get("Host") or "").split(":")[0] == "127.0.0.1"
        def do_GET(self):
            if self.path == "/?t=" + token: return self.reply(200, PAGE.replace("__TOKEN__", token), "text/html")
            if self.path == "/view" and self.ok(): return self.reply(200, json.dumps(test.view()))
            self.reply(403, "{}")
        def do_POST(self):
            if not self.ok(): return self.reply(403, "{}")
            test.act(self.rfile.read(min(int(self.headers.get("Content-Length") or 0), 32)).decode()); self.reply(200, "{}")

    class Server(ThreadingHTTPServer):
        def server_bind(self):          # HTTPServer's own version looks up this Mac's name, which can hang for half a minute
            socketserver.TCPServer.server_bind(self); self.server_name, self.server_port = self.server_address[:2]

    srv = Server(("127.0.0.1", a.web_port), H); srv.daemon_threads = True
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    url = "http://127.0.0.1:%d/?t=%s" % (srv.server_port, token)
    signal.signal(signal.SIGTERM, lambda *_: test.finished.set())
    print("The homing test is open in your browser. If it isn't, open:\n" + url, flush=True)
    if not a.no_open: webbrowser.open(url)
    threading.Thread(target=test.guard, args=(test.connect,), daemon=True).start()
    try: test.finished.wait()
    except KeyboardInterrupt: pass
    if test.state in ("moving", "still"): test.stop("The test was closed.")
    if test.put_back() is False: print("The board did not confirm its settings. Turn the gentle finish off by hand: #PSOFTHOME0")
    print("\n".join(["HOMING TEST %s" % ("FINISHED" if test.state == "done" else "ENDED EARLY")] + test.summary() + ["Saved: " + test.base + ".json"]), flush=True)
    time.sleep(0.6); return 0 if test.state == "done" else 1


if __name__ == "__main__": sys.exit(main())

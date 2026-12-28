"""End-to-end check of a real marko window. Usage: window_test.py OUTPUT_DIR (run through window_test.sh)."""
import os, subprocess, sys, time
from wl_driver import Driver
out = sys.argv[1]; root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
doc = out + "/live.md"; text = "# Live\n\n" + "".join(f"## Part {i}\n\nLorem needle ipsum [web](#part-3) dolor {i}.\n\n- a\n- b\n\n" for i in range(40)); open(doc, "w").write(text)
d = Driver(); d.keyboard(subprocess.run(["xkbcli", "compile-keymap", "--layout", "de"], capture_output=True, check=True).stdout)
p = subprocess.Popen([root + "/marko", "--foreground", doc]); time.sleep(0.6)
def rss(tag):
    s = {l.split(":")[0]: l.split()[1] for l in open(f"/proc/{p.pid}/status") if ":" in l and len(l.split()) > 1}
    print(f"{tag:12} RSS {int(s['VmRSS'])/1024:.1f} MB (anon {int(s['RssAnon'])/1024:.1f}, file {int(s['RssFile'])/1024:.1f}, shared {int(s['RssShmem'])/1024:.1f})", flush=True)
def shot(name, wait=0.45):
    time.sleep(wait); assert p.poll() is None, f"marko exited before {name}: {p.returncode}"; d.shot(f"{out}/{name}.ppm"); return open(f"{out}/{name}.ppm", "rb").read()
def expect(name, ok): print(("ok   " if ok else "FAIL ") + name, flush=True); return ok
CTRL, SHIFT = 4, 1; KEY = dict(f=33, q=16, n=49, e=18, d=32, esc=1, enter=28, home=102, end=107, t=20, a=30, c=46, minus=53, plus=27, z0=11)
shots = {"start": shot("start")}; rss("start")
def step(name, action, differs_from="start"): action(); shots[name] = shot(name); return expect(name, shots[name] != shots[differs_from])
def toggle_theme(): d.click(1160, 20); d.move(700, 400)  # its button in the title bar
d.move(700, 400); shots["start"] = shot("start")
ok = [step("wheel", lambda: d.wheel(5)), step("home", lambda: d.key(KEY["home"], CTRL), "wheel"), step("end", lambda: d.key(KEY["end"], CTRL), "home"), step("theme", toggle_theme, "end")]
d.key(KEY["home"], CTRL); step("top", lambda: None, "theme")
ok += [step("outline_off", lambda: d.key(KEY["t"], CTRL), "top"), step("outline_on", lambda: d.key(KEY["t"], CTRL), "outline_off"), step("zoom", lambda: d.key(KEY["plus"], CTRL), "outline_on")]
d.key(KEY["z0"], CTRL); time.sleep(.2)
def find():
    d.key(KEY["f"], CTRL)
    for c in "need": d.key(KEY[c])
ok += [step("find", find, "outline_on"), step("find_next", lambda: d.key(KEY["enter"]), "find")]
d.key(KEY["esc"]); time.sleep(.3)
ok.append(step("select_all", lambda: d.key(KEY["a"], CTRL), "find_next"))
d.key(KEY["c"], CTRL); time.sleep(.2)
if subprocess.run("command -v wl-paste", shell=True, capture_output=True).returncode == 0:
    pasted = subprocess.run(["wl-paste", "-n"], capture_output=True, timeout=5).stdout.decode(); ok.append(expect("clipboard", pasted.startswith("Live\n") and pasted.count("needle") == 40))
else: print("skip clipboard: wl-paste is not installed")
def save(): open(doc + ".new", "w").write("# Replaced\n\nNew text.\n"); os.rename(doc + ".new", doc)
ok.append(step("live_reload", save, "select_all"))
open(doc, "w").write(text); time.sleep(.4); rss("after use")
cpu = lambda: sum(map(int, open(f"/proc/{p.pid}/stat").read().rsplit(")", 1)[1].split()[11:13]))
before = cpu(); time.sleep(2); ok.append(expect("idle uses no CPU", cpu() == before))
d.key(KEY["q"], CTRL)
try: code = p.wait(3)
except subprocess.TimeoutExpired: p.kill(); code = "timeout"
ok.append(expect(f"quit with exit code 0 (got {code})", code == 0)); sys.exit(not all(ok))

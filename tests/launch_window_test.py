"""Calls from a terminal return at once, and all of them share one window. Usage: see window_test.sh."""
from folder_app import *

def processes(): return [int(pid) for pid in os.listdir("/proc") if pid.isdigit() and runs_here(pid)]
def runs_here(pid):
    try: return os.readlink(f"/proc/{pid}/exe") == root + "/marko" and f"XDG_RUNTIME_DIR={os.environ['XDG_RUNTIME_DIR']}\0".encode() in open(f"/proc/{pid}/environ", "rb").read()
    except OSError: return False
def call(*arguments, **options):  # like a shell does: with pipes that stay open as long as anything holds them
    begin = time.monotonic(); done = subprocess.run([root + "/marko", *arguments], capture_output=True, text=True, timeout=10, **options)
    return done.returncode, time.monotonic() - begin, done.stderr
def quits(): key("q", CTRL); return wait_for(lambda: not processes())

make_notes()
code, seconds, _ = call("alpha.md", cwd=folder); expect("the first call returns", code == 0 and seconds < 3, (code, seconds))
running = processes(); expect("and leaves one window running", len(running) == 1, running)
expect("in a session of its own", os.getsid(running[0]) == running[0]); expect_tabs("with the file", "alpha.md")
code, seconds, _ = call("sub/../beta.md", cwd=folder); expect("the second call returns", code == 0 and seconds < 1, (code, seconds))
expect_tabs("its file gets a new tab", "alpha.md", "beta.md"); expect("in the same window", processes() == running, processes())
call("gamma.md", cwd=folder + "/sub"); expect_tabs("paths are those of the caller", "alpha.md", "beta.md", "sub/gamma.md")
call(folder + "/alpha.md"); time.sleep(.6); expect_tabs("an open file is not opened twice", "alpha.md", "beta.md", "sub/gamma.md")
typed("X"); key("s", CTRL); expect("but shown", wait_for(lambda: "X" in read("alpha.md")), read("alpha.md"))
call("fresh.md", cwd=folder); time.sleep(.3); typed("new"); key("s", CTRL); expect("a file that does not exist yet can be started", wait_for(lambda: exists("fresh.md")))
call(folder + "/sub"); expect("a folder opens in the sidebar", wait_for(lambda: f"folder\t{folder}/sub\n" in session_text()), session_text())
call(); expect("a call without a file only shows the window", processes() == running, processes())
names = [f"many{i}.md" for i in range(8)]; [write(name, "# Many\n") for name in names]
calls = [subprocess.Popen([root + "/marko", f"{folder}/{name}"]) for name in names]; expect("many calls at once", all(c.wait(5) == 0 for c in calls))
expect("lose no file", wait_for(lambda: set(names) <= set(tabs())), tabs()); expect("quits", quits(), processes())

before = tabs(); call(folder + "/beta.md"); expect("a file on the command line keeps the tabs of the last session", wait_for(lambda: processes()) and wait_for(lambda: set(before) == set(tabs())), (before, tabs()))
os.kill(processes()[0], 9); wait_for(lambda: not processes()); calls = [subprocess.Popen([root + "/marko", f"{folder}/{name}"]) for name in names]
expect("after a crash, calls at once", all(c.wait(5) == 0 for c in calls)); expect("still share one window", len(processes()) == 1, processes()); expect("and quits", quits())

code, _, error = call(folder + "/photo.xyz", env=os.environ | {"WAYLAND_DISPLAY": "wayland-none"}); expect("failures are still reported to the terminal", code == 1 and "cannot connect" in error, (code, error))
code, _, error = call("--nonsense"); expect("so is wrong usage", code == 2 and "usage" in error, (code, error))

# Another name for the same desktop makes a second instance, which takes the focus away from the first one.
alias = os.environ["XDG_RUNTIME_DIR"] + "/other-name"; os.symlink(os.environ["WAYLAND_DISPLAY"], alias)
call(folder + "/alpha.md"); time.sleep(.4); call(folder + "/sub/gamma.md", env=os.environ | {"WAYLAND_DISPLAY": alias}); time.sleep(.3)
expect("two instances", len(processes()) == 2, processes()); call(folder + "/beta.md"); time.sleep(.5); typed("FOCUS"); key("s", CTRL)
expect("a call brings the window to the front", wait_for(lambda: "FOCUS" in read("beta.md")), (read("beta.md"), read("sub/gamma.md")))
for pid in processes(): os.kill(pid, 15)
sys.exit(not all(results))

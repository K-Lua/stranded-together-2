"""Samples the title's flags while a hidden game starts; one line per change."""
import json, subprocess, sys, time
sys.path.insert(0, "tools")
def ask(c):
    r = subprocess.run([sys.executable, "tools/ask.py", c], capture_output=True, text=True).stdout.strip()
    try: return json.loads(r)
    except Exception: return {}
t0 = time.time(); last = None
while time.time() - t0 < float(sys.argv[1]):
    v = []
    for a in ("@0x14623e338+0x4cc 12", "@0x14623e338+0xb88 2", "@0x14623e338+0x598 4", "@0x14623e4c0+0x160 16", "@0x14623e338+0x4f8 1"):
        v.append(ask("read " + a).get("hex", "-"))
    if v != last: print("%5.1f %s" % (time.time() - t0, " ".join(v)), flush=True); last = v
    time.sleep(0.15)

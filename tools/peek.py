"""python tools/peek.py [-g host] <global> <off>:<len> ...   bytes of the object a global points to (addresses as in the documents)"""
import json, subprocess, sys
a = sys.argv[1:]; g = []
if a[0] == "-g": g = a[:2]; a = a[2:]
ask = lambda c: json.loads(subprocess.run([sys.executable, "tools/ask.py", *g, c], capture_output=True, text=True).stdout)
o = int.from_bytes(bytes.fromhex(ask("read %s 8" % a[0])["hex"]), "little")
print(hex(o))
for s in a[1:]:
    off, n = (int(x, 0) for x in s.split(":"))
    r = ask("read %#x %d" % (o + off, n)); print("+%#x" % off, r.get("hex", r))

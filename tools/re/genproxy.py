"""Writes native/proxy/forwards.inc: every export of Windows' own winhttp.dll, forwarded by an absolute path (GLOBALROOT, so no drive
letter is assumed and the proxy cannot find itself)."""
import os, pefile
root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
pe = pefile.PE(os.path.join(os.environ["SystemRoot"], "System32", "winhttp.dll"))
target = r"\\\\.\\GLOBALROOT\\SystemRoot\\System32\\winhttp.dll"
lines = ["// Written by tools/re/genproxy.py."]
for e in pe.DIRECTORY_ENTRY_EXPORT.symbols:
    if e.name:
        lines.append('#pragma comment(linker, "/export:%s=%s.%s,@%d")' % (e.name.decode(), target, e.name.decode(), e.ordinal))
open(os.path.join(root, "native", "proxy", "forwards.inc"), "w", newline="\n").write("\n".join(lines) + "\n")
print(len(lines) - 1, "exports")

"""Function and line of an winhttp.dll address from a crash log:  python tools/where.py 0x8d727 ... [--dll build/Release/winhttp.dll]
Only true for the very build that crashed: compare the time of the run with the dll's."""
import ctypes, sys, os
a = sys.argv[1:]; dll = 'build/Release/winhttp.dll'
if '--dll' in a: i = a.index('--dll'); dll = a[i + 1]; del a[i:i + 2]
h = ctypes.windll.dbghelp; H = ctypes.c_void_p(0x1234); B = 0x10000000
h.SymSetOptions(0x12); h.SymInitialize(H, None, False)
h.SymLoadModuleEx.restype = ctypes.c_uint64
h.SymLoadModuleEx(H, None, os.path.abspath(dll).encode(), None, ctypes.c_uint64(B), 0, None, 0)
class S(ctypes.Structure):
    _fields_ = [('Size', ctypes.c_uint32), ('Type', ctypes.c_uint32), ('R', ctypes.c_uint64 * 2), ('Index', ctypes.c_uint32), ('Len', ctypes.c_uint32), ('Base', ctypes.c_uint64),
                ('Flags', ctypes.c_uint32), ('Value', ctypes.c_uint64), ('Addr', ctypes.c_uint64), ('Reg', ctypes.c_uint32), ('Scope', ctypes.c_uint32), ('Tag', ctypes.c_uint32),
                ('NameLen', ctypes.c_uint32), ('Max', ctypes.c_uint32), ('Name', ctypes.c_char * 1024)]
class L(ctypes.Structure): _fields_ = [('Size', ctypes.c_uint32), ('Key', ctypes.c_void_p), ('Line', ctypes.c_uint32), ('File', ctypes.c_char_p), ('Addr', ctypes.c_uint64)]
for x in a:
    v = B + int(x, 16); s = S(); s.Size = 88; s.Max = 1000; d = ctypes.c_uint64(); l = L(); l.Size = ctypes.sizeof(L); o = ctypes.c_uint32()
    ok = h.SymFromAddr(H, ctypes.c_uint64(v), ctypes.byref(d), ctypes.byref(s)); ln = h.SymGetLineFromAddr64(H, ctypes.c_uint64(v), ctypes.byref(o), ctypes.byref(l))
    print(x, s.Name.decode() if ok else '?', '+%#x' % d.value, '%s:%d' % (os.path.basename(l.File.decode()), l.Line) if ln else '')

#!/usr/bin/env python3
"""Checks and times the probe library (README.md): python3 measure.py [path of libprobe.so]"""
import ctypes
import pathlib
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
lib = ctypes.CDLL(sys.argv[1] if len(sys.argv) > 1 else str(HERE / "probe/target/release/libprobe.so"))
lib.xqt_typst.argtypes = [ctypes.c_char_p, ctypes.c_size_t]
lib.xqt_typst.restype = ctypes.c_size_t

HEAD = '#set page(numbering: "1")\n#set heading(numbering: "1.1")\n#set math.equation(numbering: "(1)")\n'
SECTION = """= Section %d
#lorem(260)
$ integral_0^oo e^(-x^2) dif x = sqrt(pi)/2 $ <eq%d>
As @eq%d shows. #lorem(120)
#table(columns: 3, [a],[b],[c],[1],[2],[3])
"""


def compiled(name, text):
    data = text.encode()
    start = time.perf_counter()
    size = lib.xqt_typst(data, len(data))
    print(f"{name:32} {size:8} bytes of PDF {1000 * (time.perf_counter() - start):6.0f} ms")
    return size


ok = compiled("examples/features.typ", (HERE / "examples/features.typ").read_text()) > 0
for name, sections in (("3 sections", 3), ("130 sections (102 pages)", 130)):
    text = HEAD + "".join(SECTION % (i, i, i) for i in range(sections))
    ok &= compiled(name + ", first", text) > 0
    ok &= compiled(name + ", unchanged", text) > 0
    ok &= compiled(name + ", edited", text.replace("= Section 1\n", "= Section one\n")) > 0
ok &= compiled("a broken source (0 expected)", "#foo(") == 0
sys.exit(0 if ok else 1)

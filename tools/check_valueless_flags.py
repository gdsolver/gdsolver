"""A value-less flag (`if (!std::strcmp(argv[i], "--x")) g_x = true;`) parsed inside a loop that stops at argc - 1 (`i + 1 < argc`) is never seen when the
mod appends it last (cfg dparg): this lists them. usage: python tools/check_valueless_flags.py [cli.hpp]; exit 1 when one is found."""
import re, sys
from pathlib import Path
p = Path(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).resolve().parent.parent / "dp/src/dp/cli.hpp")
L = p.read_text(encoding="utf-8", errors="replace").split("\n")
pat = re.compile(r'std::strcmp\(argv\[i\], "(--[A-Za-z0-9-]+)"\)\)\s*(?:\{\s*)?([A-Za-z_:]*g_[A-Za-z0-9_]+)\s*=\s*(?:true|false)\s*;')
bad, inside = [], False
for n, l in enumerate(L, 1):
    if re.match(r"^    for \(int i = \d+; i \+ 1 < argc; \+\+i\)", l):
        inside = True
    elif re.match(r"^    for \(int i = \d+; i < argc; \+\+i\)", l):
        inside = False
    elif inside and re.match(r"^    \}", l):
        inside = False
    m = pat.search(l)
    if inside and m and "argv[i + 1]" not in l and "argv[++i]" not in l:
        bad.append((n, m.group(1)))
for n, f in bad:
    print("%s:%d: %s is value-less but is parsed where a flag passed last is never seen" % (p.name, n, f))
print("%d found" % len(bad))
sys.exit(1 if bad else 0)

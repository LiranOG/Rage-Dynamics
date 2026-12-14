"""Generate a test-only observer on a separate copy. Never edit the historical simulator."""
import sys
from pathlib import Path
s = Path("tests/sim/loop.cpp").read_text()
anchor = "omega = next.speed;"
assert s.count(anchor) == 1
s = s.replace(anchor,anchor + """
            if (!unsafeAt && (std::abs(omega) >= 4 || std::abs(theta) >= 3))
                unsafeAt = t;
""")
s = s.replace('#include "loop.hpp"', '#include "tests/sim/loop.hpp"\nextern rd::ffb::Ns unsafeAt;')
Path(sys.argv[1]).write_text(s, encoding="utf8")

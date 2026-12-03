#!/usr/bin/env python3
"""Cross-check tools/g35/gen_vectors.py against G35Arduino's own frame encoder.

Clones sowbug/G35Arduino (BSD) into a temp dir, compiles G35String::set_color() on the host
with a stub Arduino.h that records the pin waveform, decodes each traced frame back to 26 bits
and compares them with gen_vectors.frame_bits(). G35Arduino clamps intensity to 0xCC, so the
comparison applies the same clamp.

Usage (from repo root): python3 tools/g35/crosscheck/crosscheck.py [count]
Needs: git, g++.
"""
import os, random, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
from gen_vectors import frame_bits  # noqa: E402

def main():
    count = int(sys.argv[1]) if len(sys.argv) > 1 else 5000
    with tempfile.TemporaryDirectory() as tmp:
        src = os.path.join(tmp, "G35Arduino")
        subprocess.run(["git", "clone", "--depth", "1", "-q", "https://github.com/sowbug/G35Arduino.git", src], check=True)
        exe = os.path.join(tmp, "harness")
        subprocess.run(["g++", "-std=c++17", "-I", os.path.join(HERE, "stub"), "-I", src,
                        os.path.join(HERE, "harness.cpp"), os.path.join(src, "G35String.cpp"), os.path.join(src, "G35.cpp"),
                        "-o", exe], check=True)
        rnd = random.Random(7)
        cases = [(rnd.randrange(64), rnd.randrange(256), rnd.randrange(16), rnd.randrange(16), rnd.randrange(16)) for _ in range(count)]
        out = subprocess.run([exe], input="\n".join(" ".join(map(str, c)) for c in cases) + "\n",
                             capture_output=True, text=True, check=True).stdout.split()
        bad = [(c, got) for c, got in zip(cases, out) if got != frame_bits(c[0], min(c[1], 0xCC), *c[2:])[0]]
        print(f"{len(cases)} frames compared, {len(bad)} mismatches")
        for c, got in bad[:5]:
            print("  mismatch", c, got)
        return 1 if bad or len(out) != len(cases) else 0

if __name__ == "__main__":
    sys.exit(main())

"""Writes the first books for the fuzzer:  python tests/fuzz/seeds.py FOLDER"""

import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / "compare"))
import samples  # noqa: E402

folder = pathlib.Path(sys.argv[1])
folder.mkdir(parents=True, exist_ok=True)
for n in range(400):
    kind = n % len(samples.KINDS)
    (folder / str(n)).write_bytes(bytes([kind]) + samples.make(n)[1])

#!/usr/bin/env python3
"""Write an overlay port of Cest that builds this checkout.

    python3 tools/vcpkg_overlay.py <overlay-dir>

The port in cmake/vcpkg/ports/cest downloads the release tag of its version.
This writes <overlay-dir>/cest/, the same port with the download replaced by
this source tree, to test changes to the port or to the install rules before
a release:

    vcpkg install cest --classic --overlay-ports=<overlay-dir>
"""

import pathlib
import re
import shutil
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PORT = ROOT / "cmake" / "vcpkg" / "ports" / "cest"


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    target = pathlib.Path(sys.argv[1]).resolve() / "cest"
    target.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(PORT / "vcpkg.json", target / "vcpkg.json")

    portfile = (PORT / "portfile.cmake").read_text(encoding="utf-8")
    source = ROOT.as_posix()
    local, count = re.subn(r"vcpkg_from_github\(.*?\n\)\n",
                           lambda _: f'set(SOURCE_PATH "{source}")\n',
                           portfile, count=1, flags=re.S)
    if count != 1:
        print("vcpkg_from_github() not found in the portfile", file=sys.stderr)
        return 1
    (target / "portfile.cmake").write_text(local, encoding="utf-8",
                                           newline="\n")
    print(f"Overlay port written to {target}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

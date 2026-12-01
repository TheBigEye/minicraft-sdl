#!/usr/bin/env python3
# =============================================================================
# mkzip.py -- pack a directory into a release zip (standard library only, so
# it runs on MSYS2 / macOS python alike).
#
#   mkzip.py <srcdir> <zipfile> <topfolder>
#
# Every file under <srcdir> lands in <zipfile> beneath <topfolder>/, keeping
# its relative path. Deterministic order (sorted walk) so identical inputs
# give identical zips.
# =============================================================================

import os
import sys
import zipfile


def main():
    if len(sys.argv) != 4:
        sys.stderr.write("usage: mkzip.py <srcdir> <zipfile> <topfolder>\n")
        return 2
    src, zpath, top = sys.argv[1], sys.argv[2], sys.argv[3]
    if not os.path.isdir(src):
        sys.stderr.write("mkzip.py: not a directory: %s\n" % src)
        return 1

    parent = os.path.dirname(zpath)
    if parent:
        os.makedirs(parent, exist_ok=True)

    count = 0
    with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED) as z:
        for base, dirs, files in os.walk(src):
            dirs.sort()
            for name in sorted(files):
                full = os.path.join(base, name)
                rel = os.path.relpath(full, src).replace(os.sep, "/")
                z.write(full, top + "/" + rel)
                count += 1
    print("[minicraft] zipped %d files -> %s (top folder: %s/)"
          % (count, os.path.relpath(zpath, os.getcwd()), top))
    return 0


if __name__ == "__main__":
    sys.exit(main())

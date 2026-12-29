#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Print a C source with the body of the given functions replaced by a TODO.

Usage: mkskeleton.py FILE FUNCTION...

The skeletons handed out in labs 5 and 6 are generated from the reference
sources, so the two can never diverge.  Relies on the kernel coding style: the
opening and closing braces of a function are alone in column 0.
"""
import re
import sys


def blank(lines, name):
    head = re.compile(r"^[a-z].*\b%s\(" % re.escape(name))
    for i, line in enumerate(lines):
        if not head.match(line):
            continue
        j = i
        while not lines[j].startswith(("{", "}")) and not lines[j].rstrip().endswith(";"):
            j += 1
        if lines[j].rstrip() != "{":
            continue                      # prototype
        end = lines.index("}\n", j)
        proto = " ".join(lines[i:j])
        if re.match(r"^(static )?void\b", proto):
            body = ["\t/* TODO */\n"]
        else:
            err = "-ENOSYS" if "linux/module.h" in "".join(lines) else "LIBUSB_ERROR_NOT_SUPPORTED"
            body = ["\t/* TODO */\n", "\treturn %s;\n" % err]
        lines[j + 1:end] = body
        return
    sys.exit("mkskeleton.py: function not found: " + name)


def main():
    with open(sys.argv[1], encoding="utf-8") as f:
        lines = f.readlines()
    for name in sys.argv[2:]:
        blank(lines, name)
    sys.stdout.writelines(lines)


main()

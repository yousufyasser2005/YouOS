#!/usr/bin/env python3
"""Print user/src/desktop.c with its apps/ and media/ includes written out in place.
The host tests check the desktop's source text, so they read this, not desktop.c alone."""
import re, sys, os

INC = re.compile(rb'^#include "((?:apps|media|browser)/[^"]+)"[ \t]*\n', re.M)

def expand(path, base):
    data = open(path, 'rb').read()
    return INC.sub(lambda m: expand(os.path.join(base, m.group(1).decode()), base), data)

sys.stdout.buffer.write(expand(sys.argv[1], os.path.dirname(os.path.abspath(sys.argv[1]))))

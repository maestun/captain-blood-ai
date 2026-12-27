#!/usr/bin/env python3
"""Build a native Captain Blood data directory from an edited project."""

from mod_project import rebuild, run

if __name__ == '__main__':
    run(rebuild, 'mods/assets', 'build/modded', __doc__)

#!/usr/bin/env python3
"""Extract an editable Captain Blood project from Pocketsoft game data."""

from mod_project import extract, run

if __name__ == '__main__':
    run(extract, 'data', 'mods/assets', __doc__)

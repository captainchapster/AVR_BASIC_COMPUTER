"""Lets the generators work on another design than rev 2's: set DESIGN to a folder holding a
design.py (an expansion card's tools folder, say) and it is imported instead of tools/design.py.
The output goes in the folder above that design.py."""
import os, sys
_d = os.environ.get('DESIGN')
if _d:
    sys.path.insert(0, os.path.abspath(_d))

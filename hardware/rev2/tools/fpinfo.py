"""Print a footprint's pads and size: fpinfo.py Lib:Name ..."""
import sys, os, pcbnew
FP = r'C:\Program Files\KiCad\9.0\share\kicad\footprints'
for a in sys.argv[1:]:
    lib, name = a.split(':')
    fp = pcbnew.FootprintLoad(os.path.join(FP, lib + '.pretty'), name)
    if fp is None:
        print('MISSING', a); continue
    bb = fp.GetBoundingBox(False)
    print('== %s  %.1f x %.1f mm  box x %.1f..%.1f y %.1f..%.1f' % (a, pcbnew.ToMM(bb.GetWidth()), pcbnew.ToMM(bb.GetHeight()),
          pcbnew.ToMM(bb.GetLeft()), pcbnew.ToMM(bb.GetRight()), pcbnew.ToMM(bb.GetTop()), pcbnew.ToMM(bb.GetBottom())))
    for p in fp.Pads():
        pos = p.GetPosition()
        print('   pad %-3s at %6.2f %6.2f  drill %.2f' % (p.GetNumber(), pcbnew.ToMM(pos.x), pcbnew.ToMM(pos.y), pcbnew.ToMM(p.GetDrillSize().x)))

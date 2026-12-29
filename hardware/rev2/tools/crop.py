"""Render part of a PDF page to PNG: crop.py PDF OUT.png x0 y0 x1 y1 (mm on the page) [zoom]"""
import sys, fitz
doc = fitz.open(sys.argv[1]); page = doc[0]
x0, y0, x1, y1 = [float(v) * 72 / 25.4 for v in sys.argv[3:7]]
zoom = float(sys.argv[7]) if len(sys.argv) > 7 else 4
page.get_pixmap(matrix=fitz.Matrix(zoom, zoom), clip=fitz.Rect(x0, y0, x1, y1)).save(sys.argv[2])

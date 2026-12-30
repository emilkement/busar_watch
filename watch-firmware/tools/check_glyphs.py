"""Verify required glyphs exist in the static TTFs. Usage: python tools/check_glyphs.py"""
import glob, sys
from fontTools.ttLib import TTFont
sys.stdout.reconfigure(encoding="utf-8")
REQ = {"TR": "ğĞşŞıİöÖüÜçÇ", "SYM": "°•→≥✓", "GUN": "0123456789:./-+%VM°"}
for f in sorted(glob.glob("fonts/*.ttf")):
    t = TTFont(f); cm = t.getBestCmap()
    print(f, "|", t["name"].getDebugName(4), "|", "VARIABLE!" if "fvar" in t else "static", "|", len(cm), "glyphs")
    for k, s in REQ.items():
        miss = [c for c in s if ord(c) not in cm]
        print("   ", k, "MISSING: " + " ".join(miss) if miss else "ok")
    print("    A-Z", all(ord(c) in cm for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ"),
          "a-z", all(ord(c) in cm for c in "abcdefghijklmnopqrstuvwxyz"))

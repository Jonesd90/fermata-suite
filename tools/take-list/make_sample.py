#!/usr/bin/env python3
"""Writes tests/data/take_list_sample.pdf: a made-up take list in the shape a spreadsheet's "save as PDF" gives it.

fermata 3.85.0 reads take lists from PDFs (src/ui/PdfText.h, src/ui/TakeListImport.h). The list that was given to build it for is a
person's own and stays out of the repository; this makes one of the same construction with invented pieces, so the tests have something
that is built the way the real one is:
  - every token of the file on a line of its own ("3\n0\nobj"), and each stream's /Length an object that comes AFTER the stream;
  - the text in Type0 fonts with two-byte codes (Identity-H) that mean nothing without the font's ToUnicode table (ranges and single
    codes), and widths in /W in both of its forms;
  - one BT ... ET for each cell of the table, placed with Tm, under a "cm" that turns the page upside down (so y counts from the top);
    cells drawn with Tj and with TJ (kerned, and with a gap that stands for a blank);
  - two pages; the second has no row of titles;
  - in the table: Top and End, empty TO cells, an empty FROM cell, a part with no name, a part whose numbers start again, a remark in
    the piece's column, a note that goes on to a second line, a row that is only a date, and the session's details above the titles.

Run from anywhere:  python3 tools/take-list/make_sample.py
"""
import os, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "..", "tests", "data", "take_list_sample.pdf")

# ---- two fonts: the codes are scrambled on purpose (a code is not its letter)
CHARS = " !#&'()+,-./0123456789:;?ABCDEFGHIJKLMNOPQRSTUVWXYZ_abcdefghijklmnopqrstuvwxyzáé"
def make_font(shift):
    code = {}
    for i, ch in enumerate(CHARS):
        code[ch] = 3 + ((i * 7 + shift) % len(CHARS))          # a permutation (7 and len are coprime)
    assert len(set(code.values())) == len(CHARS)
    return code
FONTS = [make_font(0), make_font(11)]
def width(ch):
    if ch in "il.,:;'!|": return 250
    if ch in " -/()": return 300
    if ch in "mwMW": return 850
    if ch.isupper() or ch.isdigit(): return 600 if ch.isupper() else 507
    return 500

def tounicode(code):
    inv = sorted((c, ch) for ch, c in code.items())
    # runs of codes whose letters count up go in as ranges, the rest one by one
    ranges, singles, i = [], [], 0
    while i < len(inv):
        j = i
        while j + 1 < len(inv) and inv[j + 1][0] == inv[j][0] + 1 and ord(inv[j + 1][1]) == ord(inv[j][1]) + 1: j += 1
        if j > i: ranges.append((inv[i][0], inv[j][0], ord(inv[i][1])))
        else: singles.append((inv[i][0], ord(inv[i][1])))
        i = j + 1
    s = "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n/CMapName /Adobe-Identity-UCS def\n/CMapType 2 def\n1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n"
    if singles:
        s += "%d beginbfchar\n" % len(singles) + "".join("<%04X> <%04X>\n" % (c, u) for c, u in singles) + "endbfchar\n"
    if ranges:
        s += "%d beginbfrange\n" % len(ranges) + "".join("<%04X> <%04X> <%04X>\n" % r for r in ranges) + "endbfrange\n"
    return (s + "endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n").encode()

def widths(code):
    inv = sorted((c, ch) for ch, c in code.items())
    half = len(inv) // 2
    a = "%d\n[\n" % inv[0][0] + "\n".join(str(width(ch)) for _, ch in inv[:half]) + "\n]\n"       # "c [w w w ...]"
    b = "".join("%d\n%d\n%d\n" % (c, c, width(ch)) for c, ch in inv[half:])                        # "c c w"
    return "[\n" + a + b + "]"

def enc(font, text):
    out = b""
    for ch in text:
        c = FONTS[font][ch]
        for byte in (c >> 8, c & 255):
            out += (b"\\" + bytes([byte])) if byte in b"()\\" else b"\\r" if byte == 13 else b"\\n" if byte == 10 else bytes([byte])
    return out
def text_width(text, size): return sum(width(ch) for ch in text) * size / 1000.0

# ---- the table. Page co-ordinates as the spreadsheet has them: 0.75 pt units, y from the top.
COLS = [("CUE", 85), ("Take #", 168), ("FROM", 228), ("TO", 304), ("Time", 374), ("Pass", 448), ("Master", 526), ("Edit/Tracking Notes - Sound", 698), ("Edit/Tracking Notes - Prod.", 962)]
ROW = 17.0
def cell(cmds, font, size, mid, y, text, how="Tj"):
    if not text: return
    x = mid - text_width(text, size) / 2.0
    cmds.append("0\n0\n0\nrg\nBT\n0\nTr\n/Font%d\n%.1f\nTf\n1.0\n0\n0\n-1.0\n%.3f\n%.3f\nTm\n0\n0\nTd\n" % (font, size, x, y))
    if how == "Tj" or len(text) < 4:
        cmds.append(b"(" + enc(font, text) + b")\nTj\nET\n")
    else:
        # in pieces, kerned - and a blank in the text left out and stood for by a gap, as some programs write it
        parts, cur = [], ""
        for i, ch in enumerate(text):
            if ch == " " and how == "gap": parts.append(cur); parts.append(-width(" ")); cur = ""; continue
            cur += ch
            if i % 5 == 4: parts.append(cur); parts.append(0 if how == "gap" else 12); cur = ""
        if cur: parts.append(cur)
        cmds.append("[\n")
        for p in parts:
            cmds.append(("%.1f\n" % p) if not isinstance(p, str) else (b"(" + enc(font, p) + b")\n"))
        cmds.append("]\nTJ\nET\n")

# (piece, take, from, to, time, pass, master, note sound, note prod)
PAGE1 = [
    ("", "01", "Top", "End", "09:05", "tutti", "", "rehearsal", ""),
    ("", "02", "Top", "31", "9:12 am", "", "", "", ""),
    ("", "03", "24", "", "9:20 am", "", "", "fs", ""),
    ("", "04", "24", "58", "9:26 am", "M", "", "40 is good", "check horn"),
    ("", "05", "50", "End", "9:31 am", "", "", "", ""),
    ("Harbour Lights", "01", "1", "", "9:50 am", "", "", "", ""),
    ("", "02", "1", "44", "9:55 am", "", "", "", ""),
    ("pickup", "03", "37", "90", "10:02 am", "", "30-36 master", "noise at the end", ""),
    ("", "04", "", "", "10:07 am", "", "", "talkback only", ""),
    ("", "05", "88", "end", "10:15 am", "", "", "", ""),
]
PAGE2 = [
    ("", "06", "112", "120", "10:21 am", "", "", "", ""),
    ("Night Ferry - 2 Crossing", "01", "Top", "16", "2:04 pm", "tutti", "", "", ""),
    ("", "02", "9", "16", "2:09 pm", "", "", "café door (bar 12)", ""),
    ("", "03", "9", "", "2:11 pm", "", "", "", ""),
    ("Night Ferry 2 - crossing", "01", "20", "27", "16:40:12", "tutti2", "", "bells OD", ""),
    ("", "02", "20", "27", "4:44 pm", "", "", "", ""),
]

def page_commands(rows, first):
    cmds = ["q\n1.0\n0\n0\n-1.0\n0\n595.0\ncm\nq\n0.75\n0\n0\n0.75\n0\n0\ncm\n1.0\n0\n0\n1.0\n24.0\n72.0\ncm\n"]
    # the grid's lines, as the spreadsheet draws them (the reader has no use for them, and must not trip on them)
    cmds.append("0.5\nw\n" + "".join("%.1f\n%.1f\nm\n%.1f\n%.1f\nl\n" % (0, y, 1067, y) for y in (150.5, 167.5, 184.5)) + "S\n")
    y = 22.4
    if first:
        cell(cmds, 0, 10.4, 70, y, "RECORDING SESSION TAKE LIST", "TJ"); y += ROW
        cell(cmds, 0, 10.4, 40, y, "Project"); cell(cmds, 0, 11.7, 258, y, "Date"); cell(cmds, 1, 10.4, 484, y, "03/02/2031"); cell(cmds, 0, 11.7, 826, y, "Notes"); y += ROW
        cell(cmds, 0, 10.4, 62, y, "Recording engineer", "TJ"); cell(cmds, 1, 10.4, 195, y, "Ada Example"); cell(cmds, 0, 11.7, 280, y, "Take room"); cell(cmds, 1, 10.4, 510, y, "Studio One, Take Street"); y += ROW
        cell(cmds, 0, 10.4, 45, y, "Sample rate"); cell(cmds, 1, 10.4, 510, y, "96"); y += ROW * 3
        for title, mid in COLS: cell(cmds, 0, 11.7 if title != "CUE" else 10.4, mid, y + (0.3 if title == "CUE" else 0), title, "TJ" if len(title) > 8 else "Tj")
        y += ROW
    else:
        y = 4.4
    for i, r in enumerate(rows):
        hows = ["Tj", "TJ", "gap"]
        for (title, mid), text in zip(COLS, r):
            cell(cmds, 1, 11.7, mid, y, text, hows[(i + len(text)) % 3])
        y += ROW
        if r[7] == "noise at the end":            # a note that goes on under its row, and a row that is only a date
            cell(cmds, 1, 11.7, COLS[7][1], y - 4.0, "second line of it"); y += ROW
    if not first: cell(cmds, 1, 11.7, COLS[4][1], y, "04/02/2031")
    cmds.append("Q\nQ\n")
    return b"".join(c if isinstance(c, bytes) else c.encode("latin1") for c in cmds)

def build():
    objs = {}            # number -> bytes (the object's body), in the order they are written
    order = []
    def put(n, body): objs[n] = body if isinstance(body, bytes) else body.encode("latin1"); order.append(n)
    def stream(n, data, length_obj):
        packed = zlib.compress(data)
        put(n, b"<<\n/Filter\n/FlateDecode\n/Length\n%d\n0\nR\n>>\nstream\n" % length_obj + packed + b"\nendstream")
        put(length_obj, "%d" % len(packed))
    put(3, "<<\n/Type\n/Catalog\n/Pages\n1\n0\nR\n>>")
    put(4, "<<\n/Creator\n(Made-up Sheets)\n/Title\n(Take list - a sample)\n>>")
    pages = [(5, 6, 8, PAGE1, True), (20, 21, 22, PAGE2, False)]
    for pg, content, length, rows, first in pages:
        put(pg, "<<\n/Type\n/Page\n/Parent\n1\n0\nR\n/MediaBox\n[\n0\n0\n842\n595\n]\n/Contents\n%d\n0\nR\n/Resources\n7\n0\nR\n>>" % content)
        stream(content, page_commands(rows, first), length)
    put(7, "<<\n/Font\n<<\n/Font0\n10\n0\nR\n/Font1\n11\n0\nR\n>>\n/ProcSet\n[\n/PDF\n/Text\n]\n>>")
    for i, (font, cid, tu, tulen) in enumerate([(10, 30, 31, 32), (11, 33, 34, 35)]):
        put(font, "<<\n/Type\n/Font\n/Subtype\n/Type0\n/BaseFont\n/SAMPLE+Sans%d\n/Encoding\n/Identity-H\n/DescendantFonts\n[\n%d\n0\nR\n]\n/ToUnicode\n%d\n0\nR\n>>" % (i, cid, tu))
        put(cid, "<<\n/Type\n/Font\n/Subtype\n/CIDFontType2\n/BaseFont\n/SAMPLE+Sans%d\n/CIDSystemInfo\n<<\n/Registry\n(Adobe)\n/Ordering\n(Identity)\n/Supplement\n0\n>>\n/DW\n0\n/W\n%s\n>>" % (i, widths(FONTS[i])))
        stream(tu, tounicode(FONTS[i]), tulen)
    put(1, "<<\n/Type\n/Pages\n/Kids\n[\n5\n0\nR\n20\n0\nR\n]\n/Count\n2\n>>")
    out = b"%PDF-1.4\n% \xe2\xe3\xcf\xd3\n"
    offsets = {}
    for n in order:
        offsets[n] = len(out)
        out += b"%d\n0\nobj\n" % n + objs[n] + b"\nendobj\n"
    top = max(objs) + 1
    xref = len(out)
    out += b"xref\n0 %d\n" % top + b"0000000000 65535 f \n" + b"".join((b"%010d 00000 n \n" % offsets[n]) if n in offsets else b"0000000000 65535 f \n" for n in range(1, top))
    out += b"trailer\n<<\n/Size\n%d\n/Root\n3\n0\nR\n/Info\n4\n0\nR\n>>\nstartxref\n%d\n%%%%EOF\n" % (top, xref)
    return out

if __name__ == "__main__":
    data = build()
    with open(OUT, "wb") as f: f.write(data)
    print("wrote", os.path.normpath(OUT), len(data), "bytes")

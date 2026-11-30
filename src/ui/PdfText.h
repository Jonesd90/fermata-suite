#pragma once
#include <juce_core/juce_core.h>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

/** fermata 3.85.0: the TEXT of a PDF, with where each piece of it sits on its page.

    Made for the take list import (TakeListImport.h): a take list kept in a spreadsheet and saved as a PDF is a table, and a table can only be
    read back when it is known where on the page each cell's text was drawn - a line of text with its blanks squeezed out cannot say whether
    "24  263  11:17 am" has an empty TO cell or an empty time.

    What it reads: PDFs that hold their text AS text (a spreadsheet or word processor's "save as PDF", a browser's print, fermata's own take
    sheet). Not a scan or a photograph of a page - there is no text in those, only a picture - and not a PDF locked with a password. It reads the
    objects of the file (the plain kind and the kind packed into object streams), the pages in their order, each page's fonts with their
    ToUnicode tables and widths, and runs the pages' drawing commands far enough to know where every piece of text starts, how wide it is
    and how big. It draws nothing and needs nothing but juce_core (which has the zlib that the streams are packed with).

    Nothing here trusts the file: every length and every reference is checked, the depth of everything nested is limited, and a file that
    makes no sense gives an error and no text - never a crash. (tests/takelist_test.cpp feeds it cut-off and scrambled files.) */
namespace td { namespace pdftext
{
/** One piece of text as the page drew it: a cell of a table, a word, a line - whatever the program that made the PDF drew in one go. */
struct Run
{
    int page = 0;                       // from 0
    float x = 0.0f, y = 0.0f;           // where it starts: points from the page's left edge, and its baseline from the page's TOP
    float width = 0.0f, size = 0.0f;    // how far it runs, and the height of its type, in points
    juce::String text;
};

struct Document
{
    int pages = 0;
    std::vector<Run> runs;              // in the order the pages drew them
    int unreadable = 0;                 // characters whose font gives no way to say which letter they are
    juce::String error;                 // not empty: the file could not be read (and why, in words for the person)
    bool ok() const { return error.isEmpty(); }
};

namespace detail
{
using juce::uint8;

struct Obj
{
    enum Kind { Null, Bool, Num, Name, Str, Arr, Dict, Ref, Kw } kind = Null;
    double num = 0.0;                                   // Num, Bool (0 / 1), Ref (the object's number)
    std::string s;                                      // Name (without its slash), Str (its bytes), Kw (the word)
    std::vector<Obj> arr;                               // Arr
    std::vector<std::pair<std::string, Obj>> dict;      // Dict
    bool hasStream = false; size_t dataAt = 0, dataEnd = 0;   // a dictionary followed by a stream: where its bytes are in the file

    bool isNum() const { return kind == Num; }
    bool isName (const char* n) const { return kind == Name && s == n; }
    int asInt() const { return kind == Num && std::abs (num) < 2.0e9 ? (int) std::lround (num) : 0; }
    const Obj* find (const char* key) const
    {
        if (kind != Dict) return nullptr;
        for (auto& kv : dict) if (kv.first == key) return &kv.second;
        return nullptr;
    }
};

inline bool isWs (int c)    { return c == 0 || c == 9 || c == 10 || c == 12 || c == 13 || c == 32; }
inline bool isDelim (int c) { return c == '(' || c == ')' || c == '<' || c == '>' || c == '[' || c == ']' || c == '{' || c == '}' || c == '/' || c == '%'; }
inline int hexVal (int c)   { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

/** Reads PDF objects out of bytes: the file itself, an object stream, a page's drawing commands, a font's ToUnicode table. */
struct Lexer
{
    const uint8* d = nullptr; size_t n = 0, p = 0;
    bool refs = true;                   // "12 0 R" is a reference (in the file; a page's commands have none)
    Lexer (const uint8* data, size_t size, size_t at = 0, bool withRefs = true) : d (data), n (size), p (juce::jmin (at, size)), refs (withRefs) {}

    bool atEnd() { skipWs(); return p >= n; }
    void skipWs()
    {
        while (p < n)
        {
            if (isWs (d[p])) ++p;
            else if (d[p] == '%') { while (p < n && d[p] != 10 && d[p] != 13) ++p; }
            else break;
        }
    }
    /** The next object; a Kw for anything that is not one (an operator, "obj", "endobj", "stream", a stray bracket). */
    Obj next (int depth = 0)
    {
        Obj o;
        skipWs();
        if (p >= n) { o.kind = Obj::Kw; return o; }
        const int c = d[p];
        if (c == '/')
        {
            ++p; o.kind = Obj::Name;
            while (p < n && ! isWs (d[p]) && ! isDelim (d[p]))
            {
                if (d[p] == '#' && p + 2 < n && hexVal (d[p + 1]) >= 0 && hexVal (d[p + 2]) >= 0) { o.s.push_back ((char) (hexVal (d[p + 1]) * 16 + hexVal (d[p + 2]))); p += 3; }
                else o.s.push_back ((char) d[p++]);
            }
            return o;
        }
        if (c == '(')
        {
            ++p; o.kind = Obj::Str;
            int open = 1;
            while (p < n)
            {
                int ch = d[p++];
                if (ch == '\\' && p < n)
                {
                    ch = d[p++];
                    if (ch == 'n') o.s.push_back ('\n'); else if (ch == 'r') o.s.push_back ('\r'); else if (ch == 't') o.s.push_back ('\t');
                    else if (ch == 'b') o.s.push_back ('\b'); else if (ch == 'f') o.s.push_back ('\f');
                    else if (ch >= '0' && ch <= '7')
                    {
                        int v = ch - '0';
                        for (int k = 0; k < 2 && p < n && d[p] >= '0' && d[p] <= '7'; ++k) v = v * 8 + (d[p++] - '0');
                        o.s.push_back ((char) (v & 255));
                    }
                    else if (ch == '\r') { if (p < n && d[p] == '\n') ++p; }       // a backslash at a line's end: the string goes on
                    else if (ch == '\n') {}
                    else o.s.push_back ((char) ch);
                }
                else if (ch == '(') { ++open; o.s.push_back ('('); }
                else if (ch == ')') { if (--open == 0) break; o.s.push_back (')'); }
                else if (ch == '\r') { if (p < n && d[p] == '\n') ++p; o.s.push_back ('\n'); }      // (a line's end inside a string is a line feed, however it is written)
                else o.s.push_back ((char) ch);
            }
            return o;
        }
        if (c == '<' && p + 1 < n && d[p + 1] == '<')
        {
            p += 2; o.kind = Obj::Dict;
            if (depth > 40) return o;
            for (;;)
            {
                skipWs();
                if (p >= n) break;
                if (d[p] == '>' ) { p += (p + 1 < n && d[p + 1] == '>') ? 2 : 1; break; }
                auto key = next (depth + 1);
                if (key.kind != Obj::Name) { if (key.kind == Obj::Kw && key.s.empty()) break; continue; }      // (something that should not be there: go on)
                auto val = next (depth + 1);
                if (val.kind == Obj::Kw) { if (val.s.empty()) break; continue; }
                o.dict.emplace_back (std::move (key.s), std::move (val));
                if (o.dict.size() > 100000) break;
            }
            return o;
        }
        if (c == '<')
        {
            ++p; o.kind = Obj::Str;
            int have = -1;
            while (p < n && d[p] != '>')
            {
                const int h = hexVal (d[p++]);
                if (h < 0) continue;
                if (have < 0) have = h; else { o.s.push_back ((char) (have * 16 + h)); have = -1; }
            }
            if (have >= 0) o.s.push_back ((char) (have * 16));
            if (p < n) ++p;
            return o;
        }
        if (c == '[')
        {
            ++p; o.kind = Obj::Arr;
            if (depth > 40) return o;
            for (;;)
            {
                skipWs();
                if (p >= n) break;
                if (d[p] == ']') { ++p; break; }
                auto v = next (depth + 1);
                if (v.kind == Obj::Kw && v.s.empty()) break;
                o.arr.push_back (std::move (v));
                if (o.arr.size() > 2000000) break;
            }
            return o;
        }
        if (c == ']' || c == '>' || c == ')' || c == '{' || c == '}') { ++p; o.kind = Obj::Kw; o.s.assign (1, (char) c); return o; }
        // a number, or a word
        const size_t start = p;
        while (p < n && ! isWs (d[p]) && ! isDelim (d[p])) ++p;
        std::string w ((const char*) d + start, p - start);
        bool number = ! w.empty(), digit = false; int dots = 0;
        for (size_t i = 0; i < w.size(); ++i)
        {
            const char ch = w[i];
            if (ch >= '0' && ch <= '9') digit = true;
            else if (ch == '.') ++dots;
            else if ((ch == '+' || ch == '-') && i == 0) {}
            else number = false;
        }
        if (number && digit && dots <= 1 && w.size() < 40)
        {
            o.kind = Obj::Num; o.num = std::atof (w.c_str());
            if (refs && dots == 0 && o.num >= 0)
            {   // "12 0 R"?
                const size_t back = p;
                skipWs();
                const size_t g0 = p;
                while (p < n && d[p] >= '0' && d[p] <= '9') ++p;
                if (p > g0 && p - g0 < 8)
                {
                    skipWs();
                    if (p < n && d[p] == 'R' && (p + 1 >= n || isWs (d[p + 1]) || isDelim (d[p + 1]))) { ++p; o.kind = Obj::Ref; return o; }
                }
                p = back;
            }
            return o;
        }
        if (w == "true" || w == "false") { o.kind = Obj::Bool; o.num = w == "true" ? 1.0 : 0.0; return o; }
        if (w == "null") return o;
        o.kind = Obj::Kw; o.s = std::move (w);
        if (o.s.empty() && p < n) ++p;                      // (never stand still)
        return o;
    }
};

inline bool inflate (const uint8* data, size_t size, juce::MemoryBlock& out, size_t atMost = (size_t) 96 << 20)
{
    juce::MemoryInputStream in (data, size, false);
    juce::GZIPDecompressorInputStream z (&in, false, juce::GZIPDecompressorInputStream::zlibFormat);
    juce::MemoryOutputStream os (out, false);
    char buf[16384];
    for (;;)
    {
        const int got = z.read (buf, (int) sizeof (buf));
        if (got <= 0) break;
        os.write (buf, (size_t) got);
        if (os.getDataSize() > atMost) return false;
    }
    os.flush();
    return out.getSize() > 0;
}

/** The objects of a PDF file. */
struct File
{
    const uint8* d = nullptr; size_t n = 0;
    std::map<int, Obj> objects;
    Obj nothing;
    bool locked = false;

    /** Finds every "12 0 obj" from the start of the file to its end (the file's own table of them is not needed, and a file whose table is
        damaged is still read), going over each stream's bytes in one step so that nothing inside a stream is taken for an object. A later
        object of the same number replaces an earlier one, as the format has it. Then unpacks the object streams. */
    void load (const uint8* data, size_t size)
    {
        d = data; n = size;
        size_t p = 0;
        while (p + 3 < n)
        {
            // the next "obj" that stands as a word, with two whole numbers before it
            const uint8* hit = nullptr;
            for (size_t i = p; i + 3 <= n; ++i)
                if (d[i] == 'o' && d[i + 1] == 'b' && d[i + 2] == 'j' && i > 0 && isWs (d[i - 1]) && (i + 3 == n || isWs (d[i + 3]) || isDelim (d[i + 3]))) { hit = d + i; break; }
            if (hit == nullptr) break;
            const size_t at = (size_t) (hit - d);
            p = at + 3;
            size_t q = at;
            while (q > 0 && isWs (d[q - 1])) --q;
            const size_t genEnd = q; while (q > 0 && d[q - 1] >= '0' && d[q - 1] <= '9') --q;
            if (q == genEnd || q == 0 || ! isWs (d[q - 1])) continue;
            while (q > 0 && isWs (d[q - 1])) --q;
            const size_t numEnd = q; while (q > 0 && d[q - 1] >= '0' && d[q - 1] <= '9') --q;
            if (q == numEnd || numEnd - q > 9 || (q > 0 && ! isWs (d[q - 1]) && ! isDelim (d[q - 1]))) continue;
            const int number = std::atoi (std::string ((const char*) d + q, numEnd - q).c_str());
            Lexer lx (d, n, at + 3);
            auto o = lx.next();
            if (o.kind == Obj::Kw) continue;
            p = lx.p;
            if (o.kind == Obj::Dict)
            {
                lx.skipWs();
                if (lx.p + 6 <= n && std::memcmp (d + lx.p, "stream", 6) == 0)
                {
                    size_t s = lx.p + 6;
                    if (s < n && d[s] == '\r') ++s;
                    if (s < n && d[s] == '\n') ++s;
                    // its end: where its /Length says, when that is a plain number and "endstream" really follows; else the next "endstream"
                    size_t e = 0;
                    if (auto* len = o.find ("Length"); len != nullptr && len->isNum() && len->num >= 0 && s + (size_t) len->num <= n)
                    {
                        size_t t = s + (size_t) len->num;
                        while (t < n && isWs (d[t])) ++t;
                        if (t + 9 <= n && std::memcmp (d + t, "endstream", 9) == 0) e = s + (size_t) len->num;
                    }
                    if (e == 0)
                    {
                        e = n;
                        for (size_t i = s; i + 9 <= n; ++i) if (d[i] == 'e' && std::memcmp (d + i, "endstream", 9) == 0) { e = i; break; }
                        if (e > s && d[e - 1] == '\n') --e;
                        if (e > s && d[e - 1] == '\r') --e;
                    }
                    o.hasStream = true; o.dataAt = s; o.dataEnd = e;
                    p = juce::jmin (n, e + 9);
                }
            }
            if (number > 0) objects[number] = std::move (o);
            if (objects.size() > 2000000) break;
        }
        // locked with a password: the file's trailer (or the stream that stands for it) names how
        for (size_t i = 0; i + 8 <= n; ++i)
            if (d[i] == '/' && std::memcmp (d + i, "/Encrypt", 8) == 0 && (i + 8 == n || isWs (d[i + 8]) || isDelim (d[i + 8]))) { locked = true; break; }
        // the objects packed into object streams
        std::vector<int> packs;
        for (auto& kv : objects) if (kv.second.hasStream) if (auto* t = kv.second.find ("Type"); t != nullptr && t->isName ("ObjStm")) packs.push_back (kv.first);
        for (int num : packs)
        {
            juce::MemoryBlock mb;
            const Obj pack = objects[num];
            if (! streamBytes (pack, mb)) continue;
            const int count = get (pack.find ("N")).asInt(), first = get (pack.find ("First")).asInt();
            if (count <= 0 || count > 1000000 || first <= 0 || (size_t) first > mb.getSize()) continue;
            Lexer head ((const uint8*) mb.getData(), (size_t) first, 0, false);
            for (int k = 0; k < count; ++k)
            {
                const auto a = head.next(), b = head.next();
                if (! a.isNum() || ! b.isNum()) break;
                const size_t at = (size_t) first + (size_t) juce::jmax (0, b.asInt());
                if (at >= mb.getSize() || a.asInt() <= 0) continue;
                Lexer lx ((const uint8*) mb.getData(), mb.getSize(), at, true);
                auto o = lx.next();
                if (o.kind != Obj::Kw && objects.find (a.asInt()) == objects.end()) objects[a.asInt()] = std::move (o);
            }
        }
    }
    /** What an object stands for: itself, or - a reference - the object it points to (references to references are followed, not for ever). */
    const Obj& get (const Obj* o) const
    {
        for (int hops = 0; o != nullptr && hops < 20; ++hops)
        {
            if (o->kind != Obj::Ref) return *o;
            const auto it = objects.find ((int) o->num);
            if (it == objects.end()) return nothing;
            o = &it->second;
        }
        return nothing;
    }
    const Obj& get (const Obj& o) const { return get (&o); }
    const Obj& at (const Obj& dict, const char* key) const { return get (get (dict).find (key)); }

    /** A stream's bytes, unpacked. Plain and Flate (zlib) streams; anything else (a picture's packing, never text's) gives false. */
    bool streamBytes (const Obj& o, juce::MemoryBlock& out) const
    {
        if (! o.hasStream || o.dataEnd < o.dataAt || o.dataEnd > n) return false;
        size_t s = o.dataAt, e = o.dataEnd;
        if (const auto& len = at (o, "Length"); len.isNum() && len.num >= 0 && s + (size_t) len.num <= n && s + (size_t) len.num <= e + 2) e = s + (size_t) len.num;
        const Obj* f = &at (o, "Filter");
        if (f->kind == Obj::Arr) { if (f->arr.empty()) f = &nothing; else if (f->arr.size() == 1) f = &get (f->arr[0]); else return false; }
        if (f->kind == Obj::Null) { out.replaceAll (d + s, e - s); return true; }
        if (! (f->isName ("FlateDecode") || f->isName ("Fl"))) return false;
        const Obj* parms = &at (o, "DecodeParms");
        if (parms->kind == Obj::Arr && parms->arr.size() == 1) parms = &get (parms->arr[0]);
        if (at (*parms, "Predictor").asInt() > 1) return false;
        return inflate (d + s, e - s, out);
    }
};

/** A 2 x 3 matrix as PDF has them: a point (x, y) goes to (a x + c y + e, b x + d y + f). */
struct Mat
{
    double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
    /** this, then m. */
    Mat then (const Mat& m) const { return { a * m.a + b * m.c, a * m.b + b * m.d, c * m.a + d * m.c, c * m.b + d * m.d, e * m.a + f * m.c + m.e, e * m.b + f * m.d + m.f }; }
    void apply (double x, double y, double& ox, double& oy) const { ox = a * x + c * y + e; oy = b * x + d * y + f; }
};

struct Font
{
    bool twoByte = false, hasMap = false;
    std::map<int, juce::String> uni;        // a code of the font -> the text it stands for
    std::map<int, float> widths;            // a code -> its width, in thousandths of the type's size
    float otherWidth = 500.0f;
};

inline juce::String utf16be (const std::string& s, int add = 0)
{
    std::vector<juce::juce_wchar> out;
    for (size_t i = 0; i + 1 < s.size(); i += 2)
    {
        juce::uint32 u = ((juce::uint32) (uint8) s[i] << 8) | (uint8) s[i + 1];
        if (i + 2 >= s.size()) u += (juce::uint32) add;                                          // (a range counts up in its last unit)
        if (u >= 0xD800 && u < 0xDC00 && i + 3 < s.size())
        {
            const juce::uint32 lo = ((juce::uint32) (uint8) s[i + 2] << 8) | (uint8) s[i + 3];
            if (lo >= 0xDC00 && lo < 0xE000) { u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00); i += 2; }
        }
        if (u != 0) out.push_back ((juce::juce_wchar) u);
    }
    out.push_back (0);
    return juce::String (juce::CharPointer_UTF32 (out.data()));
}
inline int codeOf (const std::string& s) { int v = 0; for (size_t i = 0; i < s.size() && i < 4; ++i) v = v * 256 + (uint8) s[i]; return v; }

/** A byte as the usual Western fonts of a PDF mean it when the font has no table of its own (Windows' Latin-1). */
inline juce::juce_wchar winAnsi (int c)
{
    static const juce::juce_wchar high[32] = { 0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
                                               0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178 };
    if (c >= 0x80 && c < 0xA0) return high[c - 0x80];
    return c >= 32 ? (juce::juce_wchar) c : 0;
}

inline Font readFont (const File& file, const Obj& fd)
{
    Font f;
    const auto& sub = file.at (fd, "Subtype");
    f.twoByte = sub.isName ("Type0");
    if (f.twoByte)
    {
        const auto& kids = file.at (fd, "DescendantFonts");
        if (kids.kind == Obj::Arr && ! kids.arr.empty())
        {
            const auto& cid = file.get (kids.arr[0]);
            if (const auto& dw = file.at (cid, "DW"); dw.isNum()) f.otherWidth = (float) dw.num; else f.otherWidth = 1000.0f;
            const auto& w = file.at (cid, "W");
            if (w.kind == Obj::Arr)
                for (size_t i = 0; i + 1 < w.arr.size();)
                {
                    const auto& first = file.get (w.arr[i]); const auto& second = file.get (w.arr[i + 1]);
                    if (! first.isNum()) break;
                    if (second.kind == Obj::Arr)
                    {
                        for (size_t k = 0; k < second.arr.size() && k < 70000; ++k) if (const auto& v = file.get (second.arr[k]); v.isNum()) f.widths[first.asInt() + (int) k] = (float) v.num;
                        i += 2;
                    }
                    else if (i + 2 < w.arr.size() && second.isNum())
                    {
                        const auto& v = file.get (w.arr[i + 2]);
                        if (v.isNum()) for (int c = first.asInt(); c <= second.asInt() && c - first.asInt() < 70000; ++c) f.widths[c] = (float) v.num;
                        i += 3;
                    }
                    else break;
                }
        }
    }
    else
    {
        const int first = file.at (fd, "FirstChar").asInt();
        const auto& w = file.at (fd, "Widths");
        if (w.kind == Obj::Arr) for (size_t k = 0; k < w.arr.size() && k < 1024; ++k) if (const auto& v = file.get (w.arr[k]); v.isNum()) f.widths[first + (int) k] = (float) v.num;
    }
    // the ToUnicode table: "<code> <text>" pairs and "<from> <to> <text>" ranges
    juce::MemoryBlock mb;
    if (const auto& tu = file.at (fd, "ToUnicode"); tu.hasStream && file.streamBytes (tu, mb))
    {
        Lexer lx ((const uint8*) mb.getData(), mb.getSize(), 0, false);
        int guard = 0;
        while (! lx.atEnd() && ++guard < 4000000)
        {
            const auto t = lx.next();
            if (t.kind != Obj::Kw) continue;
            if (t.s == "beginbfchar")
                for (int k = 0; k < 70000; ++k)
                {
                    const auto a = lx.next();
                    if (a.kind != Obj::Str) break;
                    const auto b = lx.next();
                    if (b.kind == Obj::Str) { f.uni[codeOf (a.s)] = utf16be (b.s); f.hasMap = true; }
                }
            else if (t.s == "beginbfrange")
                for (int k = 0; k < 70000; ++k)
                {
                    const auto a = lx.next();
                    if (a.kind != Obj::Str) break;
                    const auto b = lx.next(), c = lx.next();
                    if (b.kind != Obj::Str) break;
                    const int lo = codeOf (a.s), hi = juce::jmin (codeOf (b.s), lo + 70000);
                    if (c.kind == Obj::Str) for (int code = lo; code <= hi; ++code) f.uni[code] = utf16be (c.s, code - lo);
                    else if (c.kind == Obj::Arr) for (int code = lo; code <= hi && (size_t) (code - lo) < c.arr.size(); ++code) if (c.arr[(size_t) (code - lo)].kind == Obj::Str) f.uni[code] = utf16be (c.arr[(size_t) (code - lo)].s);
                    f.hasMap = true;
                }
        }
    }
    return f;
}

/** Runs one page's (or one form's) drawing commands for their text. */
struct Painter
{
    const File& file; Document& doc; int page = 0;
    Mat toPage;                              // from the PDF's own co-ordinates to "from the page's top left"
    std::map<int, Font> fontsByNumber;
    Painter (const File& f, Document& d) : file (f), doc (d) {}

    struct Text { Mat tm, line; const Font* font = nullptr; double size = 0, charGap = 0, wordGap = 0, stretch = 1, leading = 0, rise = 0; };

    void run (const juce::MemoryBlock& code, const Obj& resources, Mat ctm, int depth)
    {
        Lexer lx ((const uint8*) code.getData(), code.getSize(), 0, false);
        std::vector<Obj> args;
        std::vector<Mat> saved;
        Text t; Run cur; bool open = false; double endX = 0, endY = 0;
        std::vector<Font> ownFonts; ownFonts.reserve (64);       // fonts written out in the resources, not as objects of their own
        auto num = [&] (size_t fromEnd) { return args.size() >= fromEnd && args[args.size() - fromEnd].isNum() ? args[args.size() - fromEnd].num : 0.0; };
        auto close = [&]
        {
            if (open && cur.text.trim().isNotEmpty())
            {
                cur.width = (float) std::hypot (endX - (double) cur.x, endY - (double) cur.y);
                if (doc.runs.size() < 400000) doc.runs.push_back (cur);
            }
            open = false; cur = Run();
        };
        auto show = [&] (const std::string& bytes)
        {
            if (t.font == nullptr) return;
            const int step = t.font->twoByte ? 2 : 1;
            for (size_t i = 0; i + (size_t) step <= bytes.size(); i += (size_t) step)
            {
                const int glyph = step == 2 ? ((uint8) bytes[i] << 8) | (uint8) bytes[i + 1] : (uint8) bytes[i];
                const Mat m = t.tm.then (ctm).then (toPage);
                if (! open)
                {
                    double x, y, ux, uy, ox, oy; m.apply (0, t.rise, x, y); m.apply (0, t.rise + 1.0, ux, uy); m.apply (0, t.rise, ox, oy);
                    cur.page = page; cur.x = (float) x; cur.y = (float) y; cur.size = (float) (t.size * std::hypot (ux - ox, uy - oy)); open = true;
                }
                juce::String ch;
                if (auto it = t.font->uni.find (glyph); it != t.font->uni.end()) ch = it->second;
                else if (! t.font->twoByte && ! t.font->hasMap) { const auto w = winAnsi (glyph); if (w != 0) ch = juce::String::charToString (w); }
                else if (t.font->twoByte || glyph >= 32) { ++doc.unreadable; ch = juce::String::charToString ((juce::juce_wchar) 0xFFFD); }
                if (cur.text.length() < 20000) cur.text << ch;
                float w = t.font->otherWidth;
                if (auto it = t.font->widths.find (glyph); it != t.font->widths.end()) w = it->second;
                const double tx = ((double) w / 1000.0 * t.size + t.charGap + (step == 1 && glyph == 32 ? t.wordGap : 0.0)) * t.stretch;
                t.tm = Mat { 1, 0, 0, 1, tx, 0 }.then (t.tm);
                t.tm.then (ctm).then (toPage).apply (0, t.rise, endX, endY);
            }
        };
        auto moveLine = [&] (double tx, double ty) { close(); t.line = Mat { 1, 0, 0, 1, tx, ty }.then (t.line); t.tm = t.line; };

        int guard = 0;
        while (! lx.atEnd() && ++guard < 20000000)
        {
            auto o = lx.next();
            if (o.kind != Obj::Kw) { if (args.size() < 4096) args.push_back (std::move (o)); continue; }
            const auto& op = o.s;
            if (op == "q") saved.push_back (ctm);
            else if (op == "Q") { if (! saved.empty()) { close(); ctm = saved.back(); saved.pop_back(); } }
            else if (op == "cm") { if (args.size() >= 6) { close(); ctm = Mat { num (6), num (5), num (4), num (3), num (2), num (1) }.then (ctm); } }
            else if (op == "BT") { close(); t.tm = Mat(); t.line = Mat(); }
            else if (op == "ET") close();
            else if (op == "Tf")
            {
                close();
                t.size = num (1); t.font = nullptr;
                if (args.size() >= 2 && args[args.size() - 2].kind == Obj::Name)
                {
                    const auto& fonts = file.at (resources, "Font");
                    if (const Obj* ref = fonts.find (args[args.size() - 2].s.c_str()))
                    {
                        if (ref->kind == Obj::Ref)
                        {
                            auto it = fontsByNumber.find ((int) ref->num);
                            if (it == fontsByNumber.end()) it = fontsByNumber.emplace ((int) ref->num, readFont (file, file.get (*ref))).first;
                            t.font = &it->second;
                        }
                        else if (ref->kind == Obj::Dict && ownFonts.size() < 64) { ownFonts.push_back (readFont (file, *ref)); t.font = &ownFonts.back(); }
                    }
                }
            }
            else if (op == "Tm") { if (args.size() >= 6) { close(); t.line = Mat { num (6), num (5), num (4), num (3), num (2), num (1) }; t.tm = t.line; } }
            else if (op == "Td") moveLine (num (2), num (1));
            else if (op == "TD") { t.leading = -num (1); moveLine (num (2), num (1)); }
            else if (op == "T*") moveLine (0, -t.leading);
            else if (op == "TL") t.leading = num (1);
            else if (op == "Tc") t.charGap = num (1);
            else if (op == "Tw") t.wordGap = num (1);
            else if (op == "Tz") t.stretch = num (1) / 100.0;
            else if (op == "Ts") t.rise = num (1);
            else if (op == "Tj") { if (! args.empty() && args.back().kind == Obj::Str) show (args.back().s); }
            else if (op == "'")  { moveLine (0, -t.leading); if (! args.empty() && args.back().kind == Obj::Str) show (args.back().s); }
            else if (op == "\"") { if (args.size() >= 3) { t.wordGap = num (3); t.charGap = num (2); } moveLine (0, -t.leading); if (! args.empty() && args.back().kind == Obj::Str) show (args.back().s); }
            else if (op == "TJ")
            {
                if (! args.empty() && args.back().kind == Obj::Arr)
                    for (auto& part : args.back().arr)
                    {
                        if (part.kind == Obj::Str) show (part.s);
                        else if (part.isNum())
                        {
                            // a gap a fifth of the type's size or more is a blank between words that the program did not draw as a space
                            if (open && part.num < -200.0 && ! cur.text.endsWithChar (' ')) cur.text << ' ';
                            t.tm = Mat { 1, 0, 0, 1, -part.num / 1000.0 * t.size * t.stretch, 0 }.then (t.tm);
                        }
                    }
            }
            else if (op == "Do")
            {
                if (depth < 6 && ! args.empty() && args.back().kind == Obj::Name)
                {
                    const auto& x = file.get (file.at (resources, "XObject").find (args.back().s.c_str()));
                    juce::MemoryBlock inner;
                    if (x.hasStream && file.at (x, "Subtype").isName ("Form") && file.streamBytes (x, inner))
                    {
                        close();
                        Mat m;
                        if (const auto& mx = file.at (x, "Matrix"); mx.kind == Obj::Arr && mx.arr.size() == 6)
                        { double v[6]; for (int k = 0; k < 6; ++k) v[k] = file.get (mx.arr[(size_t) k]).num; m = Mat { v[0], v[1], v[2], v[3], v[4], v[5] }; }
                        const auto& own = file.at (x, "Resources");
                        run (inner, own.kind == Obj::Dict ? own : resources, m.then (ctm), depth + 1);
                    }
                }
            }
            else if (op == "ID")
            {   // a picture written into the commands: its bytes are not commands. Over them, to the "EI" that stands alone
                size_t i = lx.p;
                for (; i + 2 < lx.n; ++i) if (isWs (lx.d[i]) && lx.d[i + 1] == 'E' && lx.d[i + 2] == 'I' && (i + 3 >= lx.n || isWs (lx.d[i + 3]))) break;
                lx.p = juce::jmin (lx.n, i + 3);
            }
            args.clear();
        }
        close();
    }
};

inline void walkPages (const File& file, const Obj& node, const Obj* inheritedRes, const Obj* inheritedBox, int inheritedRot, Document& doc, Painter& painter, int depth)
{
    if (depth > 60 || doc.pages > 20000) return;
    const auto& nd = file.get (node);
    if (nd.kind != Obj::Dict) return;
    if (const auto& r = file.at (nd, "Resources"); r.kind == Obj::Dict) inheritedRes = &r;
    if (const auto& b = file.at (nd, "MediaBox"); b.kind == Obj::Arr && b.arr.size() == 4) inheritedBox = &b;
    if (const auto& r = file.at (nd, "Rotate"); r.isNum()) inheritedRot = r.asInt();
    const auto& kids = file.at (nd, "Kids");
    if (kids.kind == Obj::Arr && ! file.at (nd, "Type").isName ("Page"))
    {
        for (auto& k : kids.arr) walkPages (file, k, inheritedRes, inheritedBox, inheritedRot, doc, painter, depth + 1);
        return;
    }
    // a page
    double box[4] = { 0, 0, 612, 792 };
    if (inheritedBox != nullptr) for (int i = 0; i < 4; ++i) box[i] = file.get (inheritedBox->arr[(size_t) i]).num;
    const double x0 = juce::jmin (box[0], box[2]), x1 = juce::jmax (box[0], box[2]), y0 = juce::jmin (box[1], box[3]), y1 = juce::jmax (box[1], box[3]);
    const int rot = ((inheritedRot % 360) + 360) % 360;
    painter.page = doc.pages++;
    painter.toPage = rot == 90  ? Mat { 0, 1, 1, 0, -y0, -x0 }
                   : rot == 180 ? Mat { -1, 0, 0, 1, x1, -y0 }
                   : rot == 270 ? Mat { 0, -1, -1, 0, y1, x1 }
                                : Mat { 1, 0, 0, -1, -x0, y1 };
    juce::MemoryBlock code;
    const auto& contents = file.at (nd, "Contents");
    if (contents.kind == Obj::Arr)
    {
        for (auto& c : contents.arr) { juce::MemoryBlock one; if (file.streamBytes (file.get (c), one)) { code.append (one.getData(), one.getSize()); code.append ("\n", 1); } }
    }
    else file.streamBytes (contents, code);
    static const Obj none;
    if (code.getSize() > 0) painter.run (code, inheritedRes != nullptr ? *inheritedRes : none, Mat(), 0);
}
} // namespace detail

/** Reads the text of a PDF held in memory. */
inline Document read (const void* data, size_t size)
{
    using namespace detail;
    Document doc;
    const auto* d = (const uint8*) data;
    size_t head = 0;
    for (; head + 5 <= size && head < 1024; ++head) if (std::memcmp (d + head, "%PDF-", 5) == 0) break;
    if (size < 32 || head + 5 > size || head >= 1024) { doc.error = "This is not a PDF file."; return doc; }
    File file;
    file.load (d, size);
    if (file.locked) { doc.error = "This PDF is locked with a password, so its text cannot be read. Save a copy of it without the password and import that."; return doc; }
    // the catalogue: the object the pages hang from
    const Obj* pages = nullptr;
    for (auto& kv : file.objects)
        if (kv.second.kind == Obj::Dict && file.at (kv.second, "Type").isName ("Catalog")) { if (const auto& p = file.at (kv.second, "Pages"); p.kind == Obj::Dict) pages = &p; }
    if (pages == nullptr)
        for (auto& kv : file.objects)                                                    // (no catalogue to be found: the top of the page tree itself)
            if (kv.second.kind == Obj::Dict && file.at (kv.second, "Type").isName ("Pages") && kv.second.find ("Parent") == nullptr) pages = &kv.second;
    if (pages == nullptr) { doc.error = "This PDF could not be read: no pages were found in it (the file may be damaged or cut short)."; return doc; }
    Painter painter (file, doc);
    walkPages (file, *pages, nullptr, nullptr, 0, doc, painter, 0);
    if (doc.pages == 0) doc.error = "This PDF could not be read: no pages were found in it (the file may be damaged or cut short).";
    else if (doc.runs.empty()) doc.error = "There is no text in this PDF - its pages are pictures (a scan or a photograph of a list cannot be read). "
                                          "If the list was made in a spreadsheet, save it from there as a PDF and import that.";
    return doc;
}

inline Document read (const juce::File& f)
{
    Document doc;
    if (! f.existsAsFile()) { doc.error = "The file is not there: " + f.getFullPathName(); return doc; }
    if (f.getSize() > (juce::int64) 200 << 20) { doc.error = "This PDF is very large (" + juce::String (f.getSize() >> 20) + " MB): a take list is a few pages of text."; return doc; }
    juce::MemoryBlock mb;
    if (! f.loadFileAsData (mb)) { doc.error = "The file could not be read: " + f.getFullPathName(); return doc; }
    return read (mb.getData(), mb.getSize());
}
}} // namespace td::pdftext

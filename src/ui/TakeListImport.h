#pragma once
#include "PdfText.h"
#include "../core/Takes.h"
#include <algorithm>

/** fermata 3.85.0: a take list read back from a PDF, and what it says about the takes of a take window.

    Asked for on 30 November 2026, with a session's take list (a spreadsheet saved as a PDF: eight pages, about 280 takes of nine pieces,
    each row a take number with the bar it starts in, the bar it ends in, the time of day and notes): "I'd like fermata to be able to import
    this PDF and intelligently understand which takes contain which bars based on this list and which piece (take window) it all belongs
    to, so I don't have to go in and manually insert all the data", and "this is a decisive list and I'd want it to overwrite what I
    already have in (or give me the option to overwrite or not)".

    Three steps, each of them plain data so that each can be tested without a window:
      parse()  - the PDF's text (PdfText.h) to the list's parts: one Part for each run of takes that counts up from a low number, with the
                 name written beside its first take;
      plan()   - one Part against one take window: for every row, what the take has now and what it would get;
      apply()  - does it.

    THE TABLE. The row of column titles is found by its words ("Take", "From", "To" - whatever else is on the page above it is left alone),
    and every piece of text below it belongs to the column whose title its MIDDLE is nearest to. Positions, not the order of the words: a
    row with an empty cell has nothing where the cell is, and only where the rest stands says which cell that was. The pages after the first
    have no titles; the columns stand where they stood (a page that repeats the titles is read by its own).

    THE RULES for the bars, as the person gave them:
      - the takes of the list ARE fermata's takes of the same number;
      - FROM: a number, or "Top" (bar 1);
      - TO: a number; "End" is the last bar of the piece - the take window's "bars in the piece" when that is entered, else the highest bar
        the list names for the piece;
      - TO empty: the bar the take already ends in, when one was entered - else the FROM bar (the take is known to hold that bar);
      - "fs" (a false start) is a note, not a dud. */
namespace td { namespace takelist
{
struct Row
{
    int take = 0;
    juce::String from, to, time;            // the cells as written
    juce::String remark;                    // words in the piece's column beside a take that is not the first of its part
    juce::StringArray notes;                // every other cell with something in it ("Pass: tutti", "134 is okay")
    int page = 0;
};

/** A run of takes that counts up: a piece, or one sitting of a piece. */
struct Part
{
    juce::String name;                      // from the piece's column beside its first take (may be empty)
    std::vector<Row> rows;
};

struct List
{
    std::vector<Part> parts;
    juce::StringArray columns;              // the titles found, left to right
    juce::String error;
    int takes() const { int n = 0; for (auto& p : parts) n += (int) p.rows.size(); return n; }
};

// ---- the cells' words ----
inline bool hasDigit (const juce::String& s) { return s.containsAnyOf ("0123456789"); }
inline int firstNumber (const juce::String& s)
{
    int i = 0; const int n = s.length();
    while (i < n && ! juce::CharacterFunctions::isDigit (s[i])) ++i;
    int v = 0, digits = 0;
    while (i < n && juce::CharacterFunctions::isDigit (s[i]) && digits < 6) { v = v * 10 + (int) (s[i] - '0'); ++i; ++digits; }
    return digits > 0 ? v : 0;
}
inline bool meansTop (const juce::String& s) { const auto t = s.trim().toLowerCase(); return t == "top" || t == "start" || t == "beginning" || t == "beg" || t == "opening"; }
inline bool meansEnd (const juce::String& s) { const auto t = s.trim().toLowerCase(); return t == "end" || t == "fine" || t == "finish" || t == "to end" || t == "the end"; }

/** The highest bar the part's rows name. */
inline int highestBar (const Part& p)
{
    int hi = 0;
    for (auto& r : p.rows) hi = juce::jmax (hi, firstNumber (r.from), firstNumber (r.to));
    return hi;
}

// ---- the PDF's text to the list ----
namespace detail
{
enum class Col { Piece, Take, From, To, Time, Other };
struct Column { Col what = Col::Other; juce::String title; float x0 = 0.0f, x1 = 0.0f; float mid() const { return 0.5f * (x0 + x1); } };

inline juce::StringArray wordsOf (const juce::String& s)
{
    juce::StringArray w;
    w.addTokens (s.toLowerCase().retainCharacters ("abcdefghijklmnopqrstuvwxyz0123456789 #/-_.").replaceCharacters ("/-_.", "    "), " ", "");
    w.removeEmptyStrings();
    return w;
}
inline Col columnFor (const juce::String& title)
{
    const auto w = wordsOf (title);
    auto has = [&] (const char* x) { return w.contains (x); };
    if (has ("take") || has ("takes") || has ("tk")) return Col::Take;
    if (w.size() <= 3 && (has ("from") || has ("start") || has ("in"))) return Col::From;
    if (w.size() <= 3 && (has ("to") || has ("end") || has ("out") || has ("until"))) return Col::To;
    if (w.size() <= 2 && (has ("cue") || has ("piece") || has ("title") || has ("work") || has ("movement") || has ("mvt") || has ("name"))) return Col::Piece;
    if (w.size() <= 2 && has ("time")) return Col::Time;
    return Col::Other;
}
/** A cell's words with one blank between them (the PDF may have drawn a blank as a piece of its own, or as a no-break space). */
inline juce::String tidy (const juce::String& s)
{
    juce::String out; bool gap = false;
    for (auto c : s)
    {
        if (c == ' ' || c == 0x00A0 || c == 0x202F || c == 0x2009 || c == '\t' || c == '\n' || c == '\r') { gap = out.isNotEmpty(); continue; }
        if (gap) out << ' ';
        gap = false; out << juce::String::charToString (c);
    }
    return out;
}
inline bool looksLikeDate (const juce::String& s)
{
    const auto t = s.trim();
    int seps = 0; for (auto c : t) { if (c == '/' || c == '.' || c == '-') ++seps; else if (! juce::CharacterFunctions::isDigit (c)) return false; }
    return seps == 2 && t.length() >= 6;
}
struct Piece { float x, width, size; juce::String text; float mid() const { return x + 0.5f * width; } };
struct Line { int page; float y, size; std::vector<Piece> pieces; };
} // namespace detail

inline List parse (const pdftext::Document& doc)
{
    using namespace detail;
    List out;
    if (! doc.ok()) { out.error = doc.error; return out; }
    // the lines of each page: pieces of text on one baseline, left to right
    std::vector<Line> lines;
    {
        std::vector<const pdftext::Run*> runs;
        for (auto& r : doc.runs) if (r.text.trim().isNotEmpty() && r.size > 1.0f) runs.push_back (&r);
        std::stable_sort (runs.begin(), runs.end(), [] (const pdftext::Run* a, const pdftext::Run* b) { return a->page != b->page ? a->page < b->page : a->y < b->y; });
        for (auto* r : runs)
        {
            const auto text = tidy (r->text);
            if (text.isEmpty()) continue;
            if (lines.empty() || lines.back().page != r->page || r->y - lines.back().y > juce::jmax (2.0f, 0.35f * r->size))
                lines.push_back ({ r->page, r->y, r->size, {} });
            lines.back().pieces.push_back ({ r->x, r->width, r->size, text });
        }
        // Some programs draw a cell in one go (a spreadsheet's own PDF); others draw word by word, or letter by letter (a browser's print).
        // So what stands close together on a line is one piece: touching, it is the same word; a blank's width apart (up to 0.45 of the
        // type's size - a blank is about a quarter), the next word. Cells of a table stand further apart than that.
        for (auto& l : lines)
        {
            std::stable_sort (l.pieces.begin(), l.pieces.end(), [] (const Piece& a, const Piece& b) { return a.x < b.x; });
            std::vector<Piece> joined;
            for (auto& p : l.pieces)
            {
                if (! joined.empty())
                {
                    auto& b = joined.back();
                    const float gap = p.x - (b.x + b.width), size = juce::jmax (b.size, p.size);
                    if (gap > -0.5f * size && gap < 0.45f * size)
                    {
                        b.text = tidy (b.text + (gap > 0.12f * size ? " " : "") + p.text);
                        b.width = juce::jmax (b.width, p.x + p.width - b.x);
                        continue;
                    }
                }
                joined.push_back (p);
            }
            l.pieces = std::move (joined);
        }
    }
    // the row of titles: the first line with a "take" title and a "from" or "to" title
    auto titlesOf = [] (const Line& l)
    {
        std::vector<Column> cols;
        bool take = false, bars = false;
        for (auto& p : l.pieces)
        {
            Column c; c.what = columnFor (p.text); c.title = p.text; c.x0 = p.x; c.x1 = p.x + p.width;
            for (auto& have : cols) if (have.what == c.what && c.what != Col::Other) c.what = Col::Other;      // (a second "time" is just another column)
            take = take || c.what == Col::Take; bars = bars || c.what == Col::From || c.what == Col::To;
            cols.push_back (c);
        }
        if (! take || ! bars) cols.clear();
        return cols;
    };
    std::vector<Column> cols;
    size_t at = 0;
    for (; at < lines.size() && cols.empty(); ++at) cols = titlesOf (lines[at]);
    if (cols.empty())
    {
        out.error = "No take list was found in this PDF. fermata looks for a table with a row of titles that has \"Take\" and \"From\" (or \"To\") in it - "
                    "\"Take #, FROM, TO\", say - and a row for each take under it.";
        return out;
    }
    for (auto& c : cols) out.columns.add (c.title);
    // Where one column ends and the next begins. Not half way between the titles: a title sits in the middle of its column, and a column
    // of notes written from its left edge has its short notes nearer the title of the column before (seen with a list printed from a
    // browser: "fs" landed in "Time"). So the takes' rows are looked at: between two titles, the widest strip of the page that no row has
    // anything in is where the columns part. Only where the rows leave no such strip is it half way between the titles.
    std::vector<float> bounds;
    auto findBounds = [&] (size_t from)
    {
        std::stable_sort (cols.begin(), cols.end(), [] (const Column& a, const Column& b) { return a.mid() < b.mid(); });
        bounds.clear();
        const Column* takeCol = nullptr;
        for (auto& c : cols) if (c.what == Col::Take) takeCol = &c;
        std::vector<std::pair<float, float>> ink;                    // what the takes' rows have, and the titles themselves
        for (auto& c : cols) ink.push_back ({ c.x0, c.x1 });
        for (size_t i = from; i < lines.size() && takeCol != nullptr; ++i)
        {
            const auto& l = lines[i];
            const float reach = juce::jmax (12.0f, takeCol->x1 - takeCol->x0);
            bool isTake = false;
            for (auto& p : l.pieces)
                isTake = isTake || (p.mid() > takeCol->x0 - reach && p.mid() < takeCol->x1 + reach && p.text.length() <= 5 && p.text.containsOnly ("0123456789"));
            if (isTake) for (auto& p : l.pieces) ink.push_back ({ p.x, p.x + p.width });
        }
        std::sort (ink.begin(), ink.end());
        for (size_t i = 0; i + 1 < cols.size(); ++i)
        {
            const float lo = cols[i].mid(), hi = cols[i + 1].mid();
            float best = 0.0f, where = 0.5f * (lo + hi), covered = lo;
            for (auto& k : ink)
            {
                if (k.second <= lo) continue;
                if (k.first >= hi) break;
                if (k.first - covered > best) { best = k.first - covered; where = 0.5f * (covered + k.first); }
                covered = juce::jmax (covered, k.second);
            }
            if (hi - covered > best) { best = hi - covered; where = 0.5f * (covered + hi); }
            bounds.push_back (best >= 2.0f ? where : 0.5f * (lo + hi));
        }
    };
    findBounds (at);
    auto columnOf = [&] (float mid)
    {
        size_t i = 0;
        while (i < bounds.size() && mid >= bounds[i]) ++i;
        return i;
    };
    Row* last = nullptr; float lastY = 0.0f; int lastPage = -1; int lastTake = 0;
    for (; at < lines.size(); ++at)
    {
        const auto& l = lines[at];
        if (auto again = titlesOf (l); ! again.empty()) { cols = again; findBounds (at + 1); last = nullptr; continue; }       // the titles again, on a later page
        std::vector<juce::String> cell (cols.size());
        for (auto& p : l.pieces) { auto& c = cell[columnOf (p.mid())]; c = c.isEmpty() ? p.text : c + " " + p.text; }
        juce::String take, from, to, time, piece; juce::StringArray others;
        for (size_t i = 0; i < cols.size(); ++i)
        {
            const auto t = tidy (cell[i]);
            if (t.isEmpty()) continue;
            switch (cols[i].what)
            {
                case Col::Take: take = t; break;   case Col::From: from = t; break;   case Col::To: to = t; break;
                case Col::Time: time = t; break;   case Col::Piece: piece = t; break;
                case Col::Other:
                    // a column of notes gives its words as they are; a column of something else ("Pass", "Master") says which it was
                    others.add (cols[i].title.containsIgnoreCase ("note") || cols[i].title.containsIgnoreCase ("comment") || cols[i].title.containsIgnoreCase ("remark")
                                    ? t : cols[i].title.trim() + ": " + t);
                    break;
            }
        }
        const auto takeDigits = take.retainCharacters ("0123456789");
        const bool isTake = takeDigits.isNotEmpty() && takeDigits.length() <= 4 && take.removeCharacters ("0123456789 #.").toLowerCase().removeCharacters ("takeno").isEmpty();
        if (! isTake)
        {
            // not a take's row. Words in the notes' columns close under a take are the rest of its note (a cell on two lines); anything else
            // (a date, a heading, the page's foot) is not the list's
            if (last != nullptr && lastPage == l.page && l.y - lastY < 1.6f * juce::jmax (6.0f, l.size) && take.isEmpty() && from.isEmpty() && to.isEmpty() && piece.isEmpty())
                for (auto& o : others) if (! looksLikeDate (o.fromLastOccurrenceOf (": ", false, false))) { last->notes.add (o); lastY = l.y; }
            continue;
        }
        Row r; r.take = takeDigits.getIntValue(); r.from = from; r.to = to; r.time = time; r.notes = others; r.page = l.page;
        // a new part where the numbers start again
        if (out.parts.empty() || r.take <= lastTake) { out.parts.push_back ({}); out.parts.back().name = piece; }
        else r.remark = piece;
        out.parts.back().rows.push_back (r);
        last = &out.parts.back().rows.back(); lastY = l.y; lastPage = l.page; lastTake = r.take;
    }
    if (out.parts.empty()) out.error = "The titles of a take list were found (" + out.columns.joinIntoString (", ") + ") but no takes under them.";
    return out;
}

// ---- a part of the list against a take window ----
struct Options
{
    bool replace = true;        // bars already entered are replaced by the list's (off: only takes without bars get them)
    bool notes = true;          // the list's notes go into the takes' notes (added to what is there, never instead of it)
};

struct Change
{
    enum What { NoTake, NoBars, Same, Set, Replaces, Kept };
    int take = 0;
    juce::Uuid id = juce::Uuid::null();     // the take (null: the window has no take of this number)
    juce::String listed;                    // "Top - 49", as the list has it
    int oldIn = 0, oldOut = 0, newIn = 0, newOut = 0;
    What what = NoTake;
    juce::String note;                      // what the list says beside the take
    juce::String notesAfter;                // the take's notes after the import
    bool notesChange = false;
    bool changes() const { return what == Set || what == Replaces || notesChange; }
};

/** The note the list has for a row: its remark and its other cells. */
inline juce::String noteOf (const Row& r)
{
    juce::StringArray a;
    if (r.remark.isNotEmpty()) a.add (r.remark);
    a.addArray (r.notes);
    return a.joinIntoString ("; ");
}

/** What importing 'part' into 'w' would do, row by row. Nothing is changed. */
inline std::vector<Change> plan (const Part& part, const TakeWindowDef& w, Options opt)
{
    std::vector<Change> out;
    const int endBar = w.pieceBars > 0 ? w.pieceBars : highestBar (part);
    for (auto& r : part.rows)
    {
        Change c; c.take = r.take;
        c.listed = (r.from.isEmpty() ? juce::String ("-") : r.from) + (r.to.isNotEmpty() ? " - " + r.to : juce::String());
        c.note = noteOf (r);
        const TakeGroup* g = nullptr;
        for (auto& t : w.groups) if (t.number == r.take) { g = &t; break; }
        if (g == nullptr) { c.what = Change::NoTake; out.push_back (c); continue; }
        c.id = g->id; c.oldIn = g->barIn; c.oldOut = g->barOut; c.newIn = g->barIn; c.newOut = g->barOut; c.notesAfter = g->notes;
        const int from = meansTop (r.from) ? 1 : firstNumber (r.from);
        if (from <= 0) c.what = Change::NoBars;
        else
        {
            int to = hasDigit (r.to) ? firstNumber (r.to) : meansEnd (r.to) ? juce::jmax (endBar, from) : 0;
            if (to <= 0) to = g->barOut >= from ? g->barOut : from;         // nothing in the list: the bar already entered, else the FROM bar
            if (to < from) to = from;                                        // (a slip of the pen: a take cannot end before it starts)
            const int oldOut = g->barIn > 0 ? juce::jmax (g->barOut, g->barIn) : 0;
            if (g->barIn == from && oldOut == to) c.what = Change::Same;
            else if (g->barIn > 0 && ! opt.replace) c.what = Change::Kept;
            else { c.what = g->barIn > 0 ? Change::Replaces : Change::Set; c.newIn = from; c.newOut = to; }
        }
        if (opt.notes && c.note.isNotEmpty() && ! g->notes.containsIgnoreCase (c.note))
        {
            c.notesAfter = g->notes.trim().isEmpty() ? c.note : g->notes.trim() + "; " + c.note;
            c.notesChange = true;
        }
        out.push_back (c);
    }
    return out;
}

/** Does what a plan says. Returns how many takes changed. (The edits' pieces carry their take's bars as well: the caller sets those -
    see TakeListWindow.h - as the take window does when bars are typed.) */
inline int apply (const std::vector<Change>& plan, TakeWindowDef& w)
{
    int n = 0;
    for (auto& c : plan)
    {
        if (! c.changes()) continue;
        auto* g = w.findGroup (c.id);
        if (g == nullptr) continue;
        if (c.what == Change::Set || c.what == Change::Replaces) { g->barIn = c.newIn; g->barOut = c.newOut; }
        if (c.notesChange) g->notes = c.notesAfter;
        ++n;
    }
    return n;
}

// ---- which take window a part belongs to ----
/** How alike two names are, 0 to 1: the words they share (numbers count as words - "Chapel 4" is not "Chapel 2"). */
inline double alike (const juce::String& a, const juce::String& b)
{
    auto words = [] (const juce::String& s)
    {
        juce::StringArray w;
        juce::String cur; bool digits = false;
        auto flush = [&] { if (cur.isNotEmpty() && cur != "the" && cur != "of" && cur != "a" && cur != "no") w.addIfNotAlreadyThere (cur); cur.clear(); };
        for (auto c : s.toLowerCase())
        {
            const bool d = juce::CharacterFunctions::isDigit (c), l = juce::CharacterFunctions::isLetter (c);
            if (! d && ! l) { flush(); continue; }
            if (cur.isNotEmpty() && d != digits) flush();          // "sym2" is "sym" and "2"
            digits = d; cur << c;
        }
        flush();
        return w;
    };
    const auto wa = words (a), wb = words (b);
    if (wa.isEmpty() || wb.isEmpty()) return 0.0;
    int both = 0;
    for (auto& x : wa) if (wb.contains (x)) ++both;
    return 2.0 * both / (double) (wa.size() + wb.size());
}

/** For each part, the take window it is most likely of (an index into 'names'), or -1. Each window is given to one part at most - the
    one it fits best - so two sittings of one piece do not both land on it unasked; the person sets the second. */
inline std::vector<int> guessWindows (const List& list, const juce::StringArray& names)
{
    std::vector<int> out (list.parts.size(), -1);
    struct Pair { double score; int part, window; };
    std::vector<Pair> pairs;
    for (int p = 0; p < (int) list.parts.size(); ++p)
        for (int n = 0; n < names.size(); ++n)
            if (const double s = alike (list.parts[(size_t) p].name, names[n]); s > 0.5) pairs.push_back ({ s, p, n });       // (more than half their words: "Night Ferry 2 Crossing" is not "Night Ferry 4 Landing")
    std::stable_sort (pairs.begin(), pairs.end(), [] (const Pair& a, const Pair& b) { return a.score > b.score; });
    std::vector<bool> taken ((size_t) names.size(), false);
    for (auto& pr : pairs)
        if (out[(size_t) pr.part] < 0 && ! taken[(size_t) pr.window]) { out[(size_t) pr.part] = pr.window; taken[(size_t) pr.window] = true; }
    return out;
}
}} // namespace td::takelist

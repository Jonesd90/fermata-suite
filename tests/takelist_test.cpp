// Headless test of the take list import (fermata 3.85.0): reading a PDF's text with where it stands (src/ui/PdfText.h), finding the take
// list's table in it, and what the list does to the takes of a take window (src/ui/TakeListImport.h).
// Run from the repository's top folder (the two sample lists are in tests/data; both are made up - see tools/take-list).
#include "../src/ui/TakeListImport.h"
#include "../src/core/Pdf.h"
#include <cstdio>

using namespace td;
static int failures = 0, checks = 0;
#define CHECK(cond) do { ++checks; if (! (cond)) { ++failures; std::printf ("  FAIL line %d: %s\n", __LINE__, #cond); } } while (0)
#define SECTION(name) std::printf ("-- %s\n", name)

static const takelist::Row* rowOf (const takelist::Part& p, int take) { for (auto& r : p.rows) if (r.take == take) return &r; return nullptr; }
static TakeWindowDef windowWith (int takes)
{
    TakeWindowDef w; w.id = juce::Uuid(); w.name = "W";
    for (int i = 1; i <= takes; ++i) { TakeGroup g; g.id = juce::Uuid(); g.number = i; w.groups.push_back (g); }
    return w;
}
static TakeGroup& take (TakeWindowDef& w, int n) { for (auto& g : w.groups) if (g.number == n) return g; static TakeGroup none; return none; }
static const takelist::Change* changeOf (const std::vector<takelist::Change>& p, int take) { for (auto& c : p) if (c.take == take) return &c; return nullptr; }

int main (int argc, char** argv)
{
    const juce::File data = juce::File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "tests/data");
    const auto sampleFile = data.getChildFile ("take_list_sample.pdf"), browserFile = data.getChildFile ("take_list_browser.pdf");

    SECTION ("the text of a PDF, with where it stands");
    const auto doc = pdftext::read (sampleFile);
    CHECK (doc.ok() && doc.pages == 2 && doc.unreadable == 0 && doc.runs.size() > 60);
    {
        const pdftext::Run* title = nullptr; const pdftext::Run* takeTitle = nullptr; const pdftext::Run* cafe = nullptr; const pdftext::Run* p2 = nullptr;
        for (auto& r : doc.runs)
        {
            if (r.text == "RECORDING SESSION TAKE LIST") title = &r;
            if (r.text == "Take #") takeTitle = &r;
            if (r.text.contains ("caf")) cafe = &r;
            if (r.page == 1 && r.text == "112") p2 = &r;
        }
        CHECK (title != nullptr && takeTitle != nullptr && cafe != nullptr && p2 != nullptr);
        if (title != nullptr && takeTitle != nullptr)
        {
            // the sheet's units are 0.75 pt, set in 24 from the left and 72 from the top (tools/take-list/make_sample.py): the title's
            // baseline is 22.4 units down, and "Take #" is centred on 168 units across
            CHECK (title->page == 0 && std::abs (title->y - 0.75f * (72.0f + 22.4f)) < 0.2f && std::abs (title->size - 0.75f * 10.4f) < 0.05f);
            CHECK (std::abs (takeTitle->x + 0.5f * takeTitle->width - 0.75f * (24.0f + 168.0f)) < 0.3f && takeTitle->width > 15.0f && takeTitle->width < 40.0f);
            CHECK (takeTitle->y > title->y + 60.0f);                                       // further down the page: y counts from the top
        }
        if (cafe != nullptr) CHECK (cafe->text == juce::String (juce::CharPointer_UTF8 ("caf\xc3\xa9 door (bar 12)")));      // letters outside ASCII, brackets in the bytes, a blank drawn as a gap
        if (p2 != nullptr) CHECK (p2->y < 60.0f);                                          // the second page starts at its top (76.4 units of 0.75 pt down)
    }

    SECTION ("the take list in it");
    const auto list = takelist::parse (doc);
    CHECK (list.error.isEmpty() && list.parts.size() == 4 && list.takes() == 16);
    CHECK (list.columns.joinIntoString ("|") == "CUE|Take #|FROM|TO|Time|Pass|Master|Edit/Tracking Notes - Sound|Edit/Tracking Notes - Prod.");
    if (list.parts.size() == 4)
    {
        const auto& a = list.parts[0]; const auto& b = list.parts[1]; const auto& c = list.parts[2]; const auto& d = list.parts[3];
        CHECK (a.name.isEmpty() && a.rows.size() == 5);                                   // the first piece has no name in the list
        CHECK (b.name == "Harbour Lights" && b.rows.size() == 6);                         // (its sixth take is on the second page, which has no titles)
        CHECK (c.name == "Night Ferry - 2 Crossing" && c.rows.size() == 3 && d.name == "Night Ferry 2 - crossing" && d.rows.size() == 2);
        auto* a1 = rowOf (a, 1); auto* a3 = rowOf (a, 3); auto* a4 = rowOf (a, 4);
        CHECK (a1 != nullptr && a1->from == "Top" && a1->to == "End" && a1->time == "09:05" && a1->notes.joinIntoString ("|") == "Pass: tutti|rehearsal");
        CHECK (a3 != nullptr && a3->from == "24" && a3->to.isEmpty() && a3->time == "9:20 am" && a3->notes.joinIntoString ("|") == "fs");      // the empty TO cell stays empty: the time is not taken for it
        CHECK (a4 != nullptr && a4->notes.joinIntoString ("|") == "Pass: M|40 is good|check horn");
        auto* b1 = rowOf (b, 1); auto* b3 = rowOf (b, 3); auto* b4 = rowOf (b, 4); auto* b5 = rowOf (b, 5); auto* b6 = rowOf (b, 6);
        CHECK (b1 != nullptr && b1->from == "1" && b1->to.isEmpty() && b1->remark.isEmpty());
        // words in the piece's column beside a later take are a remark, not a new piece; a note's second line belongs to its take
        CHECK (b3 != nullptr && b3->remark == "pickup" && b3->from == "37" && b3->to == "90" && b3->notes.joinIntoString ("|") == "Master: 30-36 master|noise at the end|second line of it");
        CHECK (b4 != nullptr && b4->from.isEmpty() && b4->to.isEmpty() && b4->notes.joinIntoString ("|") == "talkback only");
        CHECK (b5 != nullptr && b5->to == "end" && b6 != nullptr && b6->from == "112" && b6->to == "120" && b6->page == 1);
        CHECK (rowOf (d, 1) != nullptr && rowOf (d, 1)->time == "16:40:12" && rowOf (d, 2)->notes.isEmpty());                // (the date under the last row is nobody's note)
        CHECK (takelist::highestBar (a) == 58 && takelist::highestBar (b) == 120 && takelist::highestBar (c) == 16);
        CHECK (takelist::noteOf (*b3) == "pickup; Master: 30-36 master; noise at the end; second line of it");
    }

    SECTION ("a list printed from a browser: drawn letter by letter, its notes written from the left");
    {
        const auto bdoc = pdftext::read (browserFile);
        const auto bl = takelist::parse (bdoc);
        CHECK (bdoc.ok() && bl.error.isEmpty() && bl.parts.size() == 2 && bl.takes() == 8);
        CHECK (bl.columns.joinIntoString ("|") == "Piece|Take|From|To|Time|Notes");
        if (bl.parts.size() == 2)
        {
            CHECK (bl.parts[0].name == "Harbour Lights" && bl.parts[1].name == "Night Ferry" && bl.parts[0].rows.size() == 5);
            auto* r1 = rowOf (bl.parts[0], 1); auto* r3 = rowOf (bl.parts[0], 3); auto* r4 = rowOf (bl.parts[0], 4);
            CHECK (r1 != nullptr && r1->from == "Top" && r1->to == "End" && r1->notes.joinIntoString ("|") == "rehearsal, whole piece");
            // "fs" stands at the left of a wide column, nearer the title "Time" than the title "Notes": it is a note all the same
            CHECK (r3 != nullptr && r3->from == "37" && r3->to.isEmpty() && r3->time == "9:20 am" && r3->notes.joinIntoString ("|") == "fs");
            CHECK (r4 != nullptr && r4->notes.joinIntoString ("|") == juce::String (juce::CharPointer_UTF8 ("40 is good - caf\xc3\xa9 door at 52")));
            CHECK (rowOf (bl.parts[1], 2) != nullptr && rowOf (bl.parts[1], 2)->time == "2:09 pm" && rowOf (bl.parts[1], 2)->notes.joinIntoString ("|") == "bells late");
        }
    }

    SECTION ("the bars a take gets");
    if (list.parts.size() == 4)
    {
        const auto& part = list.parts[1];                  // Harbour Lights: 1 (1 - ), 2 (1 - 44), 3 (37 - 90), 4 (no bars), 5 (88 - end), 6 (112 - 120)
        takelist::Options opt;
        {
            auto w = windowWith (5);                       // (no take 6 in this window)
            const auto p = takelist::plan (part, w, opt);
            CHECK (p.size() == 6);
            using W = takelist::Change;
            auto* c1 = changeOf (p, 1); auto* c2 = changeOf (p, 2); auto* c4 = changeOf (p, 4); auto* c5 = changeOf (p, 5); auto* c6 = changeOf (p, 6);
            CHECK (c1 != nullptr && c1->what == W::Set && c1->newIn == 1 && c1->newOut == 1);                    // TO empty and nothing entered: the FROM bar
            CHECK (c2 != nullptr && c2->what == W::Set && c2->newIn == 1 && c2->newOut == 44 && ! c2->notesChange);
            CHECK (c4 != nullptr && c4->what == W::NoBars && c4->notesChange && c4->notesAfter == "talkback only" && c4->changes());     // no bar in the list: the note still goes in
            CHECK (c5 != nullptr && c5->what == W::Set && c5->newIn == 88 && c5->newOut == 120);                 // "end": the highest bar the list names for the piece
            CHECK (c6 != nullptr && c6->what == W::NoTake && c6->id.isNull() && ! c6->changes());
            CHECK (takelist::apply (p, w) == 5);
            CHECK (take (w, 1).barIn == 1 && take (w, 1).barOut == 1 && take (w, 3).barIn == 37 && take (w, 3).barOut == 90 && take (w, 5).barOut == 120);
            CHECK (take (w, 3).notes == "pickup; Master: 30-36 master; noise at the end; second line of it" && take (w, 4).notes == "talkback only" && take (w, 4).barIn == 0);
            // the same list again changes nothing
            const auto again = takelist::plan (part, w, opt);
            int would = 0; for (auto& c : again) would += c.changes();
            CHECK (would == 0 && changeOf (again, 2)->what == W::Same && changeOf (again, 1)->what == W::Same && takelist::apply (again, w) == 0);
        }
        {   // "end" with the piece's bars entered in the take window
            auto w = windowWith (6); w.pieceBars = 133;
            const auto p = takelist::plan (part, w, opt);
            CHECK (changeOf (p, 5)->newOut == 133 && changeOf (p, 6)->newIn == 112 && changeOf (p, 6)->newOut == 120);
        }
        {   // TO empty: the bar already entered is used - when it is not before the list's FROM bar
            using W = takelist::Change;
            auto w = windowWith (6);
            take (w, 1).barIn = 1; take (w, 1).barOut = 30;
            CHECK (changeOf (takelist::plan (part, w, opt), 1)->what == W::Same);
            take (w, 1).barIn = 5; take (w, 1).barOut = 30;
            const auto pa = takelist::plan (part, w, opt);
            auto* c = changeOf (pa, 1);
            CHECK (c->what == W::Replaces && c->newIn == 1 && c->newOut == 30 && c->oldIn == 5);
            // (take 3 of the first part starts in bar 24 with an empty TO: an OUT bar of 10 is before it and cannot stand)
            auto w2 = windowWith (5); take (w2, 3).barIn = 2; take (w2, 3).barOut = 10;
            const auto pb = takelist::plan (list.parts[0], w2, opt);
            auto* c3 = changeOf (pb, 3);
            CHECK (c3->what == W::Replaces && c3->newIn == 24 && c3->newOut == 24);
            // a number in the list always wins over what is entered
            take (w, 2).barIn = 1; take (w, 2).barOut = 60;
            const auto pc = takelist::plan (part, w, opt);
            auto* c2 = changeOf (pc, 2);
            CHECK (c2->what == W::Replaces && c2->newOut == 44);
        }
        {   // "Replace bars that are already entered" off: only takes with no bars get them
            using W = takelist::Change;
            auto w = windowWith (6);
            take (w, 2).barIn = 3; take (w, 2).barOut = 9; take (w, 2).notes = "mine";
            takelist::Options keep; keep.replace = false;
            const auto p = takelist::plan (part, w, keep);
            CHECK (changeOf (p, 2)->what == W::Kept && changeOf (p, 2)->newIn == 3 && changeOf (p, 3)->what == W::Set);
            CHECK (takelist::apply (p, w) == 5 && take (w, 2).barIn == 3 && take (w, 2).barOut == 9 && take (w, 3).barIn == 37);
            // notes are added to, never replaced; and not at all when that box is off
            CHECK (take (w, 3).notes.startsWith ("pickup") && take (w, 2).notes == "mine");
            auto w3 = windowWith (6); take (w3, 3).notes = "my own note";
            takelist::apply (takelist::plan (part, w3, opt), w3);
            CHECK (take (w3, 3).notes == "my own note; pickup; Master: 30-36 master; noise at the end; second line of it");
            auto w4 = windowWith (6); takelist::Options noNotes; noNotes.notes = false;
            takelist::apply (takelist::plan (part, w4, noNotes), w4);
            CHECK (take (w4, 3).notes.isEmpty() && take (w4, 4).notes.isEmpty() && take (w4, 3).barIn == 37);
        }
        // the first part: Top is bar 1; End there is 58 (its highest bar); a false start is a note and nothing else
        {
            auto w = windowWith (5);
            const auto p = takelist::plan (list.parts[0], w, opt);
            CHECK (changeOf (p, 1)->newIn == 1 && changeOf (p, 1)->newOut == 58 && changeOf (p, 5)->newIn == 50 && changeOf (p, 5)->newOut == 58);
            takelist::apply (p, w);
            CHECK (take (w, 3).notes == "fs" && ! take (w, 3).dud && take (w, 3).barIn == 24 && take (w, 3).barOut == 24);
        }
    }
    CHECK (takelist::firstNumber ("b. 49") == 49 && takelist::firstNumber ("Top") == 0 && takelist::meansTop (" TOP ") && takelist::meansEnd ("End") && ! takelist::meansEnd ("49"));

    SECTION ("which take window a part belongs to");
    {
        CHECK (takelist::alike ("Night Ferry - 2 Crossing", "Night Ferry 2 Crossing") > 0.99 && takelist::alike ("Night Ferry - 2 Crossing", "Night Ferry 4 Landing") <= 0.5);
        CHECK (takelist::alike ("Suite 2 Slow Dance", "Sui2 Slow Dance") >= 0.5 && takelist::alike ("", "Harbour") == 0.0 && takelist::alike ("Harbour", "Harbour ") > 0.99);
        CHECK (takelist::alike ("Chapel - 4 Tower", "Chapel 2 Nave") < 0.5);                // (the number is a word: piece 4 is not piece 2)
        const auto g = takelist::guessWindows (list, { "Opening", "Night Ferry 2 Crossing", "Harbour lights" });
        // the part with no name is nobody's; two sittings of one piece do not both land on its take window unasked
        CHECK (g.size() == 4 && g[0] == -1 && g[1] == 2 && g[2] == 1 && g[3] == -1);
        // half the words alike is not enough: another movement of the same work is not this one
        const auto g2 = takelist::guessWindows (list, { "Night Ferry 4 Landing", "Harbour" });
        CHECK (g2.size() == 4 && g2[2] == -1 && g2[3] == -1 && g2[1] == 1);                 // ("Harbour Lights" is "Harbour": two of three words)
    }

    SECTION ("fermata's own PDFs read back (plain fonts, nothing packed)");
    {
        pdf::Document d;
        d.newPage();
        d.text (40.0f, 60.0f, juce::String (juce::CharPointer_UTF8 ("Take sheet: Dvo\xc5\x99\xc3\xa1k (caf\xc3\xa9)")), pdf::Bold, 14.0f);
        d.text (40.0f, 90.0f, "Take   From   To", pdf::Regular, 10.0f);
        d.newPage();
        d.text (300.0f, 400.0f, "second page", pdf::Italic, 9.0f);
        const auto mb = d.toPdf();
        const auto back = pdftext::read (mb.getData(), mb.getSize());
        CHECK (back.ok() && back.pages == 2 && back.runs.size() == 3);
        if (back.runs.size() == 3)
        {
            CHECK (back.runs[0].text.contains (juce::String (juce::CharPointer_UTF8 ("(caf\xc3\xa9)"))) && std::abs (back.runs[0].x - 40.0f) < 0.1f && std::abs (back.runs[0].y - 60.0f) < 0.1f && std::abs (back.runs[0].size - 14.0f) < 0.1f);
            CHECK (back.runs[2].page == 1 && back.runs[2].text == "second page" && std::abs (back.runs[2].y - 400.0f) < 0.1f);
        }
        CHECK (takelist::parse (back).error.contains ("No take list was found"));          // (titles and nothing under them... and not even "From" in a cell of its own)
    }

    SECTION ("files that are not what they should be: an error in words, never a crash");
    {
        juce::MemoryBlock whole;
        CHECK (sampleFile.loadFileAsData (whole) && whole.getSize() > 4000);
        CHECK (pdftext::read (nullptr, 0).error.isNotEmpty() && pdftext::read ("hello, this is not a PDF at all, just some text....", 52).error == "This is not a PDF file.");
        CHECK (pdftext::read (data.getChildFile ("no such file.pdf")).error.contains ("not there"));
        CHECK (takelist::parse (pdftext::read (data.getChildFile ("marker_list_sample.txt"))).error == "This is not a PDF file.");
        // cut short at every length: whatever is read, it returns
        int readable = 0;
        for (size_t n = 0; n <= whole.getSize(); n += 97)
        {
            const auto cut = pdftext::read (whole.getData(), n);
            readable += cut.ok();
            (void) takelist::parse (cut);
        }
        CHECK (readable >= 1);                               // (the last lengths still hold every object)
        // bytes changed at random, 400 times over
        juce::Random rnd (20261130);
        int survived = 0;
        for (int round = 0; round < 400; ++round)
        {
            juce::MemoryBlock m (whole);
            auto* b = (juce::uint8*) m.getData();
            const int hits = 1 + rnd.nextInt (12);
            for (int k = 0; k < hits; ++k) b[(size_t) rnd.nextInt ((int) m.getSize())] = (juce::uint8) rnd.nextInt (256);
            const auto r = pdftext::read (m.getData(), m.getSize());
            (void) takelist::parse (r);
            ++survived;
        }
        CHECK (survived == 400);
        // a locked PDF says so
        const char locked[] = "%PDF-1.4\n1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n2 0 obj\n<< /Type /Pages /Kids [] /Count 0 >>\nendobj\ntrailer\n<< /Root 1 0 R /Encrypt 9 0 R >>\n%%EOF\n";
        CHECK (pdftext::read (locked, sizeof (locked) - 1).error.contains ("password"));
        // a page with nothing written on it (a scan is this, with a picture): said in words
        const char blank[] = "%PDF-1.4\n1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n2 0 obj\n<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n"
                             "3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] /Contents 4 0 R >>\nendobj\n4 0 obj\n<< /Length 18 >>\nstream\n0 0 m 10 10 l S  \n\nendstream\nendobj\ntrailer\n<< /Root 1 0 R >>\n%%EOF\n";
        const auto nb = pdftext::read (blank, sizeof (blank) - 1);
        CHECK (nb.pages == 1 && nb.runs.empty() && nb.error.contains ("no text in this PDF"));
        // objects that point at each other for ever, and a page tree that is its own child
        const char loop[] = "%PDF-1.4\n1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n2 0 obj\n<< /Type /Pages /Kids [2 0 R 3 0 R] /Count 5 0 R >>\nendobj\n3 0 obj\n4 0 R\nendobj\n4 0 obj\n3 0 R\nendobj\n5 0 obj\n5 0 R\nendobj\n%%EOF\n";
        CHECK (pdftext::read (loop, sizeof (loop) - 1).error.isNotEmpty());
    }

    std::printf (failures == 0 ? "TAKE LIST TESTS PASSED (%d checks)\n" : "%d of the take list checks FAILED\n", failures == 0 ? checks : failures);
    return failures == 0 ? 0 : 1;
}

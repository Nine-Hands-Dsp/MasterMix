#pragma once
#include <juce_graphics/juce_graphics.h>
#include <string>
#include <vector>

//==============================================================================
//  Petit écrivain PDF (A4, polices de base Helvetica / Helvetica-Bold en WinAnsi, tracés vectoriels, pièce jointe).
//  Aucune police embarquée, aucune dépendance : le PDF s'ouvre partout. Coordonnées en points, origine en bas à gauche.
//==============================================================================
namespace mm::pdf
{
    using namespace juce;
    static const short kHelv[256] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 278, 278, 355, 556, 556, 889, 667, 191, 333, 333, 389, 584, 278, 333, 278, 278, 556, 556, 556, 556, 556, 556, 556, 556, 556, 556, 278, 278, 584, 584, 584, 556, 1015, 667, 667, 722, 722, 667, 611, 778, 722, 278, 500, 667, 556, 833, 722, 778, 667, 778, 722, 667, 611, 722, 667, 944, 667, 667, 611, 278, 278, 278, 469, 556, 333, 556, 556, 500, 556, 556, 278, 556, 556, 222, 222, 500, 222, 833, 556, 556, 556, 556, 333, 500, 278, 556, 500, 722, 500, 500, 500, 334, 260, 334, 584, 350, 556, 350, 222, 556, 333, 1000, 556, 556, 333, 1000, 667, 333, 1000, 350, 611, 350, 350, 222, 222, 333, 333, 350, 556, 1000, 333, 1000, 500, 333, 944, 350, 500, 667, 278, 333, 556, 556, 556, 556, 260, 556, 333, 737, 370, 556, 584, 333, 737, 333, 400, 584, 333, 333, 333, 556, 537, 278, 333, 333, 365, 556, 834, 834, 834, 611, 667, 667, 667, 667, 667, 667, 1000, 722, 667, 667, 667, 667, 278, 278, 278, 278, 722, 722, 778, 778, 778, 778, 778, 584, 778, 722, 722, 722, 722, 667, 667, 611, 556, 556, 556, 556, 556, 556, 889, 500, 556, 556, 556, 556, 278, 278, 278, 278, 556, 556, 556, 556, 556, 556, 556, 584, 611, 556, 556, 556, 556, 500, 556, 500 };
    static const short kHelvB[256] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 278, 333, 474, 556, 556, 889, 722, 238, 333, 333, 389, 584, 278, 333, 278, 278, 556, 556, 556, 556, 556, 556, 556, 556, 556, 556, 333, 333, 584, 584, 584, 611, 975, 722, 722, 722, 722, 667, 611, 778, 722, 278, 556, 722, 611, 833, 722, 778, 667, 778, 722, 667, 611, 722, 667, 944, 667, 667, 611, 333, 278, 333, 584, 556, 333, 556, 611, 556, 611, 556, 333, 611, 611, 278, 278, 556, 278, 889, 611, 611, 611, 611, 389, 556, 333, 611, 556, 778, 556, 556, 500, 389, 280, 389, 584, 350, 556, 350, 278, 556, 500, 1000, 556, 556, 333, 1000, 667, 333, 1000, 350, 611, 350, 350, 278, 278, 500, 500, 350, 556, 1000, 333, 1000, 556, 333, 944, 350, 500, 667, 278, 333, 556, 556, 556, 556, 280, 556, 333, 737, 370, 556, 584, 333, 737, 333, 400, 584, 333, 333, 333, 611, 556, 278, 333, 333, 365, 556, 834, 834, 834, 611, 722, 722, 722, 722, 722, 722, 1000, 722, 667, 667, 667, 667, 278, 278, 278, 278, 722, 722, 778, 778, 778, 778, 778, 584, 778, 722, 722, 722, 722, 667, 667, 611, 556, 556, 556, 556, 556, 556, 889, 556, 556, 556, 556, 556, 278, 278, 278, 278, 611, 611, 611, 611, 611, 611, 611, 584, 611, 611, 611, 611, 611, 556, 611, 556 };

    // texte Unicode -> octets WinAnsi (CP1252) ; les caractères absents deviennent « ? »
    inline std::string toWinAnsi (const String& s)
    {
        std::string out;
        for (auto p = s.getCharPointer(); ! p.isEmpty();)
        {
            const juce_wchar c = p.getAndAdvance();
            if (c < 0x80 || (c >= 0xA0 && c <= 0xFF)) { out += (char) (unsigned char) c; continue; }
            static const struct { juce_wchar u; unsigned char b; } map[] = {
                { 0x20AC, 0x80 }, { 0x201A, 0x82 }, { 0x0192, 0x83 }, { 0x201E, 0x84 }, { 0x2026, 0x85 }, { 0x2020, 0x86 }, { 0x2021, 0x87 }, { 0x02C6, 0x88 },
                { 0x2030, 0x89 }, { 0x0160, 0x8A }, { 0x2039, 0x8B }, { 0x0152, 0x8C }, { 0x017D, 0x8E }, { 0x2018, 0x91 }, { 0x2019, 0x92 }, { 0x201C, 0x93 },
                { 0x201D, 0x94 }, { 0x2022, 0x95 }, { 0x2013, 0x96 }, { 0x2014, 0x97 }, { 0x02DC, 0x98 }, { 0x2122, 0x99 }, { 0x0161, 0x9A }, { 0x203A, 0x9B },
                { 0x0153, 0x9C }, { 0x017E, 0x9E }, { 0x0178, 0x9F }, { 0x202F, 0x20 }, { 0x2009, 0x20 }, { 0x2212, 0x2D } };
            unsigned char b = '?';
            for (auto& m : map) if (m.u == c) { b = m.b; break; }
            out += (char) b;
        }
        return out;
    }

    inline std::string num (double v)
    {
        char b[32]; std::snprintf (b, sizeof (b), "%.2f", v);
        std::string s (b);
        while (! s.empty() && s.back() == '0') s.pop_back();
        if (! s.empty() && s.back() == '.') s.pop_back();
        return s == "-0" ? "0" : s;
    }

    class Writer
    {
    public:
        static constexpr float W = 595.2756f, H = 841.8898f;   // A4
        enum Font { regular = 1, bold = 2 };

        void newPage() { pages.emplace_back(); }
        std::string& c() { return curIdx >= 0 ? pages[(size_t) curIdx] : pages.back(); }
        int numPages() const { return (int) pages.size(); }
        // ajoute un élément (pied de page) à chaque page, une fois leur nombre connu : fn (numéro, total)
        template <typename F> void addFooters (F fn)
        {
            const int n = (int) pages.size();
            for (int i = 0; i < n; ++i) { curIdx = i; fn (i + 1, n); }
            curIdx = -1;
        }

        static float textWidth (const String& s, float size, Font f)
        {
            const auto t = toWinAnsi (s);
            double w = 0;
            for (unsigned char ch : t) w += (f == bold ? kHelvB : kHelv)[ch];
            return (float) (w * size / 1000.0);
        }

        // couleurs, traits
        void fillColour (Colour col)   { c() += num (col.getFloatRed()) + " " + num (col.getFloatGreen()) + " " + num (col.getFloatBlue()) + " rg\n"; }
        void strokeColour (Colour col) { c() += num (col.getFloatRed()) + " " + num (col.getFloatGreen()) + " " + num (col.getFloatBlue()) + " RG\n"; }
        void lineWidth (float w) { c() += num (w) + " w\n"; }
        void dash (float on, float off) { c() += "[" + num (on) + " " + num (off) + "] 0 d\n"; }
        void noDash() { c() += "[] 0 d\n"; }

        void rect (float x, float y, float w, float h, bool fill, bool stroke)
        {
            c() += num (x) + " " + num (y) + " " + num (w) + " " + num (h) + " re " + paint (fill, stroke) + "\n";
        }
        void roundRect (float x, float y, float w, float h, float r, bool fill, bool stroke)
        {
            r = jmin (r, w * 0.5f, h * 0.5f);
            const float k = 0.5523f * r;
            auto& s = c();
            s += num (x + r) + " " + num (y) + " m\n";
            s += num (x + w - r) + " " + num (y) + " l\n";
            s += num (x + w - r + k) + " " + num (y) + " " + num (x + w) + " " + num (y + r - k) + " " + num (x + w) + " " + num (y + r) + " c\n";
            s += num (x + w) + " " + num (y + h - r) + " l\n";
            s += num (x + w) + " " + num (y + h - r + k) + " " + num (x + w - r + k) + " " + num (y + h) + " " + num (x + w - r) + " " + num (y + h) + " c\n";
            s += num (x + r) + " " + num (y + h) + " l\n";
            s += num (x + r - k) + " " + num (y + h) + " " + num (x) + " " + num (y + h - r + k) + " " + num (x) + " " + num (y + h - r) + " c\n";
            s += num (x) + " " + num (y + r) + " l\n";
            s += num (x) + " " + num (y + r - k) + " " + num (x + r - k) + " " + num (y) + " " + num (x + r) + " " + num (y) + " c\n";
            s += paint (fill, stroke) + "\n";
        }
        void circle (float cx, float cy, float r) { roundRect (cx - r, cy - r, 2 * r, 2 * r, r, true, false); }
        void line (float x1, float y1, float x2, float y2) { c() += num (x1) + " " + num (y1) + " m " + num (x2) + " " + num (y2) + " l S\n"; }
        void polyline (const std::vector<Point<float>>& p)
        {
            if (p.size() < 2) return;
            auto& s = c();
            s += num (p[0].x) + " " + num (p[0].y) + " m\n";
            for (size_t i = 1; i < p.size(); ++i) s += num (p[i].x) + " " + num (p[i].y) + " l\n";
            s += "S\n";
        }
        // tracé JUCE (coordonnées vers le bas) placé dans la boîte (x, y en bas à gauche, w, h), rempli
        void fillPath (const Path& path, Rectangle<float> box)
        {
            const auto b = path.getBounds();
            if (b.isEmpty()) return;
            const float sc = jmin (box.getWidth() / b.getWidth(), box.getHeight() / b.getHeight());
            auto X = [&] (float px) { return box.getX() + (px - b.getX()) * sc; };
            auto Y = [&] (float py) { return box.getY() + box.getHeight() - (py - b.getY()) * sc; };
            auto& s = c();
            Path::Iterator it (path);
            float lx = 0, ly = 0;
            while (it.next())
            {
                switch (it.elementType)
                {
                    case Path::Iterator::startNewSubPath: s += num (X (it.x1)) + " " + num (Y (it.y1)) + " m\n"; lx = it.x1; ly = it.y1; break;
                    case Path::Iterator::lineTo: s += num (X (it.x1)) + " " + num (Y (it.y1)) + " l\n"; lx = it.x1; ly = it.y1; break;
                    case Path::Iterator::quadraticTo:
                    {
                        const float c1x = lx + 2.0f / 3.0f * (it.x1 - lx), c1y = ly + 2.0f / 3.0f * (it.y1 - ly);
                        const float c2x = it.x2 + 2.0f / 3.0f * (it.x1 - it.x2), c2y = it.y2 + 2.0f / 3.0f * (it.y1 - it.y2);
                        s += num (X (c1x)) + " " + num (Y (c1y)) + " " + num (X (c2x)) + " " + num (Y (c2y)) + " " + num (X (it.x2)) + " " + num (Y (it.y2)) + " c\n";
                        lx = it.x2; ly = it.y2; break;
                    }
                    case Path::Iterator::cubicTo:
                        s += num (X (it.x1)) + " " + num (Y (it.y1)) + " " + num (X (it.x2)) + " " + num (Y (it.y2)) + " " + num (X (it.x3)) + " " + num (Y (it.y3)) + " c\n";
                        lx = it.x3; ly = it.y3; break;
                    case Path::Iterator::closePath: s += "h\n"; break;
                    default: break;
                }
            }
            s += path.isUsingNonZeroWinding() ? "f\n" : "f*\n";
        }

        // texte ; align : 0 gauche, 1 centré, 2 droite
        void text (float x, float y, const String& t, float size, Font f, int align = 0)
        {
            if (align == 1) x -= textWidth (t, size, f) * 0.5f;
            else if (align == 2) x -= textWidth (t, size, f);
            std::string e;
            for (unsigned char ch : toWinAnsi (t)) { if (ch == '(' || ch == ')' || ch == '\\') e += '\\'; e += (char) ch; }
            c() += "BT /F" + std::to_string ((int) f) + " " + num (size) + " Tf " + num (x) + " " + num (y) + " Td (" + e + ") Tj ET\n";
        }
        // découpe en lignes d'une largeur maximale
        static StringArray wrap (const String& t, float size, Font f, float width)
        {
            StringArray lines; String cur;
            for (auto& w : StringArray::fromTokens (t, " ", ""))
            {
                const String test = cur.isEmpty() ? w : cur + " " + w;
                if (textWidth (test, size, f) <= width || cur.isEmpty()) cur = test;
                else { lines.add (cur); cur = w; }
            }
            if (cur.isNotEmpty()) lines.add (cur);
            return lines;
        }

        // assemblage ; la pièce jointe est écrite telle quelle (non compressée) pour être relue par MasterMix
        MemoryBlock finish (const String& title, const String& author, const String& subject, const String& attachName, const std::string& attachData)
        {
            std::vector<std::string> objs;
            auto add = [&] (const std::string& o) { objs.push_back (o); return (int) objs.size(); };
            const int fR = add ("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>");
            const int fB = add ("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>");
            const int pagesId = add ("");    // rempli plus bas
            std::vector<int> kids;
            for (auto& p : pages)
            {
                MemoryOutputStream z;
                {
                    GZIPCompressorOutputStream gz (z, 6);
                    gz.write (p.data(), p.size());
                }
                std::string data ((const char*) z.getData(), z.getDataSize());
                const int cs = add ("<< /Length " + std::to_string (data.size()) + " /Filter /FlateDecode >>\nstream\n" + data + "\nendstream");
                kids.push_back (add ("<< /Type /Page /Parent " + std::to_string (pagesId) + " 0 R /MediaBox [0 0 " + num (W) + " " + num (H) + "] /Resources << /Font << /F1 "
                                     + std::to_string (fR) + " 0 R /F2 " + std::to_string (fB) + " 0 R >> >> /Contents " + std::to_string (cs) + " 0 R >>"));
            }
            std::string k;
            for (auto id : kids) k += std::to_string (id) + " 0 R ";
            objs[(size_t) pagesId - 1] = "<< /Type /Pages /Kids [" + k + "] /Count " + std::to_string (kids.size()) + " >>";
            auto pdfString = [] (const String& s)
            {
                std::string e = "(";
                for (unsigned char ch : toWinAnsi (s)) { if (ch == '(' || ch == ')' || ch == '\\') e += '\\'; e += (char) ch; }
                return e + ")";
            };
            std::string names;
            if (! attachData.empty())
            {
                const int ef = add ("<< /Type /EmbeddedFile /Subtype /text#2Fxml /Length " + std::to_string (attachData.size()) + " >>\nstream\n" + attachData + "\nendstream");
                const int fs = add ("<< /Type /Filespec /F " + pdfString (attachName) + " /UF " + pdfString (attachName) + " /Desc (MasterMix settings) /EF << /F "
                                    + std::to_string (ef) + " 0 R >> >>");
                names = " /Names << /EmbeddedFiles << /Names [" + pdfString (attachName) + " " + std::to_string (fs) + " 0 R] >> >>";
            }
            const int cat = add ("<< /Type /Catalog /Pages " + std::to_string (pagesId) + " 0 R" + names + " >>");
            const int info = add ("<< /Title " + pdfString (title) + " /Author " + pdfString (author) + " /Subject " + pdfString (subject)
                                  + " /Producer (MasterMix) /CreationDate (D:" + Time::getCurrentTime().formatted ("%Y%m%d%H%M%S").toStdString() + ") >>");
            std::string out = "%PDF-1.7\n%\xE2\xE3\xCF\xD3\n";
            std::vector<size_t> offs;
            for (size_t i = 0; i < objs.size(); ++i)
            {
                offs.push_back (out.size());
                out += std::to_string (i + 1) + " 0 obj\n" + objs[i] + "\nendobj\n";
            }
            const size_t xref = out.size();
            out += "xref\n0 " + std::to_string (objs.size() + 1) + "\n0000000000 65535 f \n";
            for (auto o : offs) { char b[24]; std::snprintf (b, sizeof (b), "%010zu 00000 n \n", o); out += b; }
            out += "trailer\n<< /Size " + std::to_string (objs.size() + 1) + " /Root " + std::to_string (cat) + " 0 R /Info " + std::to_string (info) + " 0 R >>\nstartxref\n"
                 + std::to_string (xref) + "\n%%EOF\n";
            return MemoryBlock (out.data(), out.size());
        }

    private:
        std::vector<std::string> pages;
        int curIdx = -1;
        static std::string paint (bool fill, bool stroke) { return fill && stroke ? "B" : fill ? "f" : "S"; }
    };
}

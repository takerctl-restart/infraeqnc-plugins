#pragma once
// Part map: a picture of an editor with every part boxed and numbered, and a table of the numbers, so a change
// to the window can be asked for by number. Used by the snapshot tools only (never built into a plugin).
//
// The numbers live in tools/parts/<plugin>.json and do not change: a part keeps its number for good, a part
// seen for the first time gets the next number at the end, and a part that is gone keeps its line.
//
//   ix::partmap::Part      one part: a key that does not change, its box in editor pixels, and whether it is an
//                          area holding other parts (drawn in another colour)
//   ix::partmap::shoot     takes the editor in its current state, with the parts found in it
//   ix::partmap::write     reads the registry, adds new keys, draws each picture and writes one table
//   ix::partmap::addUnlisted  every visible child component not covered by a listed part, so a new control
//                          shows up with a number even before the collector knows about it

#include <juce_gui_basics/juce_gui_basics.h>
#include <set>

namespace ix::partmap
{
struct Part
{
    juce::String key;                    // stable: "knob:gain", "tone:Lead", "header" ...
    juce::Rectangle<float> box;          // editor coordinates
    bool area = false;                   // a region that holds other parts
    juce::Component* component = nullptr;
    juce::String name, code;             // only used when the key is new to the registry
};

inline juce::Rectangle<float> boxOf (juce::Component& c, juce::Component& editor)
{
    return editor.getLocalArea (c.getParentComponent(), c.getBounds()).toFloat();
}

// The box of a line of text drawn into r (centred vertically), as tight as the text
inline juce::Rectangle<float> textBox (juce::Rectangle<float> r, const juce::String& text, juce::FontOptions font,
                                       juce::Justification just = juce::Justification::centredLeft)
{
    const float w = juce::GlyphArrangement::getStringWidth (juce::Font (font), text) + 4.0f, h = font.getHeight() + 4.0f;
    const float x = just.testFlags (juce::Justification::right) ? r.getRight() - w
                  : just.testFlags (juce::Justification::horizontallyCentred) ? r.getCentreX() - w / 2 : r.getX() - 2.0f;
    return { x, r.getCentreY() - h / 2, w, h };
}

// ix::drawHeader's two texts: the plugin's name at the left, the brand at the right
inline void addHeader (std::vector<Part>& parts, juce::Rectangle<int> header, const juce::String& plugin, const juce::String& code)
{
    const auto r = header.toFloat();
    parts.push_back ({ "header:name", textBox (r, plugin, juce::FontOptions (17.0f, juce::Font::bold)), false, nullptr,
                       juce::String::fromUTF8 (u8"プラグインの名前（") + plugin + juce::String::fromUTF8 (u8"）"), code + " (ix::drawHeader)" });
    parts.push_back ({ "header:brand", textBox (r, juce::String::fromUTF8 ("infr\xc3\xa6qnc"), juce::FontOptions (13.0f),
                                                juce::Justification::centredRight),
                       false, nullptr, juce::String::fromUTF8 (u8"ブランド名（infræqnc）"), code + " (ix::drawHeader)" });
}

inline void addUnlisted (juce::Component& editor, std::vector<Part>& parts)
{
    std::set<juce::Component*> covered;
    std::function<void (juce::Component*)> cover = [&] (juce::Component* c)
    {
        covered.insert (c);
        for (auto* k : c->getChildren()) cover (k);
    };
    for (auto& p : parts)
        if (p.component != nullptr) cover (p.component);

    std::function<void (juce::Component*)> walk = [&] (juce::Component* c)
    {
        for (auto* k : c->getChildren())
        {
            if (! k->isVisible() || covered.count (k) > 0) continue;
            // Inside one listed part's box (a knob's name label, say): it belongs to that part
            const auto kb = boxOf (*k, editor);
            if (std::any_of (parts.begin(), parts.end(), [&] (const Part& p) { return ! p.area && p.box.expanded (0.5f).contains (kb); }))
                continue;
            if (dynamic_cast<juce::TooltipWindow*> (k) != nullptr) continue;
            juce::String what = typeid (*k).name();
            what = what.fromLastOccurrenceOf (" ", false, false);
            if (auto* b = dynamic_cast<juce::Button*> (k)) what << " \"" << b->getButtonText() << "\"";
            else if (auto* l = dynamic_cast<juce::Label*> (k)) what << " \"" << l->getText() << "\"";
            else if (k->getName().isNotEmpty()) what << " \"" << k->getName() << "\"";
            parts.push_back ({ "unlisted:" + what, boxOf (*k, editor), false, k, {}, {} });
            cover (k);
        }
    };
    walk (&editor);
}

struct Entry { int no = 0; juce::String key, name, code, note; };

inline std::vector<Entry> readRegistry (const juce::File& f)
{
    std::vector<Entry> out;
    const auto v = juce::JSON::parse (f.loadFileAsString());
    if (auto* arr = v["parts"].getArray())
        for (const auto& e : *arr)
            out.push_back ({ (int) e["no"], e["key"].toString(), e["name"].toString(), e["code"].toString(), e["note"].toString() });
    return out;
}

inline void writeRegistry (const juce::File& f, const juce::String& plugin, const std::vector<Entry>& entries)
{
    // One line per part, so a diff shows exactly which numbers were added
    juce::String s;
    s << "{\n  \"plugin\": " << juce::JSON::toString (plugin) << ",\n"
      << "  \"about\": \"Numbers for the parts of the window. A number never changes or comes back: new parts go at the end.\",\n"
      << "  \"parts\": [\n";
    for (size_t i = 0; i < entries.size(); ++i)
    {
        const auto& e = entries[i];
        s << "    { \"no\": " << e.no << ", \"key\": " << juce::JSON::toString (e.key)
          << ", \"name\": " << juce::JSON::toString (e.name) << ", \"code\": " << juce::JSON::toString (e.code)
          << ", \"note\": " << juce::JSON::toString (e.note) << " }" << (i + 1 < entries.size() ? ",\n" : "\n");
    }
    s << "  ]\n}\n";
    f.replaceWithText (s, false, false, "\n");
}

inline juce::String cell (juce::String t) { return t.replace ("|", "\\|").replace ("\n", " "); }

// One picture of the window in one state, with the parts found in it
struct Shot
{
    juce::String suffix;   // "" for the only picture, else part of the file name: <plugin>-parts-<suffix>.png
    juce::String label;    // the state, for the table
    juce::Image image;
    std::vector<Part> parts;
};

// Takes the editor as it is now. Call again after changing the state for another picture.
inline Shot shoot (juce::Component& editor, std::vector<Part> parts, const juce::String& label, const juce::String& suffix = {})
{
    auto img = editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f).convertedToFormat (juce::Image::ARGB);
    return { suffix, label, juce::Image (juce::SoftwareImageType().convert (img)), std::move (parts) };   // drawn on the CPU from here
}

// Draws the boxes and numbers onto a shot's image (twice the editor's size): areas in amber, controls in cyan
inline void drawNumbers (Shot& shot, std::map<juce::String, int>& numberOf)
{
    constexpr float scale = 2.0f;
    auto parts = shot.parts;
    juce::Graphics g (shot.image);
    const juce::Colour areaCol { 0xffffb020 }, partCol { 0xff20e0ff };
    const juce::Font font { juce::FontOptions (19.0f, juce::Font::bold) };
    const auto bounds = shot.image.getBounds().toFloat();
    std::vector<juce::Rectangle<float>> tags;

    // Areas first so the controls inside them are drawn on top
    std::stable_sort (parts.begin(), parts.end(), [] (const Part& a, const Part& b) { return a.area && ! b.area; });
    for (const auto& p : parts)
    {
        const auto b = (p.box * scale).reduced (1.0f);
        g.setColour (p.area ? areaCol : partCol);
        g.drawRect (b, p.area ? 2.0f : 2.5f);
    }
    std::vector<juce::Rectangle<float>> controls;   // tags stay off the other controls, so their names stay readable
    for (const auto& p : parts)
        if (! p.area) controls.push_back ((p.box * scale).reduced (2.0f));
    for (const auto& p : parts)
    {
        const auto b = p.box * scale;
        const juce::String t (numberOf[p.key]);
        const float w = juce::GlyphArrangement::getStringWidth (font, t) + 10.0f, h = 24.0f;
        const bool small = b.getWidth() < 60.0f && b.getHeight() < 60.0f;
        std::vector<juce::Rectangle<float>> tries;
        if (small)   // a point on a graph: beside it first, its own name is usually above or below
            tries = { { b.getRight() + 1.0f, b.getCentreY() - h / 2, w, h }, { b.getX() - w - 1.0f, b.getCentreY() - h / 2, w, h },
                      { b.getRight() + 1.0f, b.getY() - h, w, h }, { b.getX() - w - 1.0f, b.getBottom(), w, h },
                      { b.getX(), b.getBottom() + 1.0f, w, h }, { b.getX(), b.getY() - h - 1.0f, w, h } };
        else   // over the top-left corner, else just inside the top-right one (names start at the left)
            tries = { { b.getX(), b.getY() - h, w, h }, { b.getCentreX() - w / 2, b.getY() - h, w, h },
                      { b.getRight() - w - 2.0f, b.getY() + 2.0f, w, h }, { b.getX() + 2.0f, b.getY() + 2.0f, w, h },
                      { b.getX() + 2.0f, b.getBottom() - h - 2.0f, w, h }, { b.getRight() - w - 2.0f, b.getBottom() - h - 2.0f, w, h },
                      { b.getRight() - w, b.getY() - h, w, h }, { b.getX() - w, b.getY(), w, h }, { b.getRight(), b.getY(), w, h },
                      { b.getX(), b.getBottom(), w, h } };
        const size_t preferred = small ? tries.size() : 2;   // the rest cost one point, like covering its own text
        auto score = [&] (juce::Rectangle<float> r, size_t index)   // 0 is clear; tags on tags count most
        {
            int n = index >= preferred ? 1 : 0;
            for (const auto& o : tags) n += o.intersects (r) ? 100 : 0;
            for (const auto& c : controls) n += (c.intersects (r) && ! c.contains (b.reduced (2.0f))) ? 2 : 0;   // worse than covering its own
            return n;
        };
        juce::Rectangle<float> tag;
        int best = 1 << 30;
        for (size_t i = 0; i < tries.size(); ++i)
        {
            const auto r = tries[i].constrainedWithin (bounds);
            const int sc = score (r, i);
            if (sc < best) { best = sc; tag = r; }
            if (sc == 0) break;
        }
        tags.push_back (tag);
        g.setColour (juce::Colours::black.withAlpha (0.88f));
        g.fillRoundedRectangle (tag, 3.0f);
        g.setColour (p.area ? areaCol : partCol);
        g.drawRoundedRectangle (tag, 3.0f, 1.5f);
        g.setColour (juce::Colours::white);
        g.setFont (font);
        g.drawText (t, tag, juce::Justification::centred);
    }
}

// Numbers every part of every shot (new keys go to the end of the registry), writes each picture and one
// table. Returns the number of parts that were new to the registry.
inline int write (std::vector<Shot> shots, const juce::String& plugin, const juce::File& registry, const juce::File& outDir)
{
    auto entries = readRegistry (registry);
    int next = 1, added = 0;
    for (const auto& e : entries) next = std::max (next, e.no + 1);
    std::map<juce::String, int> numberOf;
    for (const auto& e : entries) numberOf[e.key] = e.no;
    std::map<juce::String, juce::StringArray> seenIn;   // key -> the pictures it is in
    for (const auto& shot : shots)
        for (const auto& p : shot.parts)
        {
            seenIn[p.key].addIfNotAlreadyThere (shot.label);
            if (numberOf.count (p.key) == 0)
            {
                numberOf[p.key] = next;
                entries.push_back ({ next, p.key, p.name.isNotEmpty() ? p.name : "(new) " + p.key, p.code, {} });
                std::printf ("new part %d: %s\n", next, p.key.toRawUTF8());
                ++next; ++added;
            }
        }
    writeRegistry (registry, plugin, entries);

    const auto slug = plugin.toLowerCase();
    auto fileOf = [&] (const Shot& s) { return slug + "-parts" + (s.suffix.isEmpty() ? juce::String() : "-" + s.suffix) + ".png"; };
    for (auto& shot : shots)
    {
        drawNumbers (shot, numberOf);
        juce::FileOutputStream os (outDir.getChildFile (fileOf (shot)));
        os.setPosition (0); os.truncate();
        juce::PNGImageFormat().writeImageToStream (shot.image, os);
    }

    // Table, in number order
    const bool many = shots.size() > 1;
    std::sort (entries.begin(), entries.end(), [] (const Entry& a, const Entry& b) { return a.no < b.no; });
    juce::String md;
    md << "# " << plugin << " の部品の番号\n\n";
    if (many)
    {
        md << "画像";
        for (size_t i = 0; i < shots.size(); ++i) md << (i > 0 ? "、" : "") << "`" << fileOf (shots[i]) << "`";
        md << " の番号と、部品の名前、コード上の名前の対応です。どの画像でも、同じ部品には同じ番号が付いています。";
    }
    else
        md << "画像 `" << fileOf (shots[0]) << "` の番号と、部品の名前、コード上の名前の対応です。";
    md << "番号は変わりません。部品が増えたときは後ろに新しい番号が付き、なくなった部品の番号は欠番として残ります。"
       << "橙色の枠はほかの部品を含む領域、水色の枠は一つの部品です。\n\n";
    if (many)
    {
        md << "画像の状態：\n\n";
        for (const auto& s : shots) md << "- `" << fileOf (s) << "`（" << s.label << "）\n";
        md << "\n| 番号 | 部品 | コード上の名前 | 出ている画像 | メモ |\n|---:|---|---|---|---|\n";
    }
    else
        md << "画像の状態：" << shots[0].label << "\n\n| 番号 | 部品 | コード上の名前 | メモ |\n|---:|---|---|---|\n";
    for (const auto& e : entries)
    {
        auto note = e.note;
        const auto& in = seenIn[e.key];
        if (many)
        {
            const auto where = in.isEmpty() ? juce::String::fromUTF8 (u8"（どの画像にも出ていません）") : in.joinIntoString (", ");
            md << "| " << e.no << " | " << cell (e.name) << " | " << cell (e.code) << " | " << cell (where) << " | " << cell (note) << " |\n";
        }
        else
        {
            if (in.isEmpty()) note = (note.isEmpty() ? juce::String() : note + " ") + juce::String::fromUTF8 (u8"（この画像には出ていません）");
            md << "| " << e.no << " | " << cell (e.name) << " | " << cell (e.code) << " | " << cell (note) << " |\n";
        }
    }
    outDir.getChildFile (slug + "-parts.md").replaceWithText (md, false, false, "\n");
    return added;
}
} // namespace ix::partmap

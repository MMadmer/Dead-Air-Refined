// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The outlines of TrueType fonts, the pictures letters are drawn from and the pages these lie on (xrEngine/Text).
#include "ui_paper.h"

#include <algorithm>

namespace
{
struct FontWriter
{
    xr_vector<u8> bytes;

    FontWriter& U16(int value)
    {
        bytes.push_back(u8(value >> 8));
        bytes.push_back(u8(value));
        return *this;
    }
    FontWriter& U32(u32 value) { return U16(int(value >> 16)).U16(int(value & 0xFFFF)); }
    FontWriter& Zeros(size_t count)
    {
        bytes.resize(bytes.size() + count);
        return *this;
    }
};

struct FontPoint
{
    int x, y;
    bool on;
};

// A glyph of one contour, every coordinate a word.
xr_vector<u8> one_contour(std::initializer_list<FontPoint> points)
{
    FontWriter glyph;
    glyph.U16(1).Zeros(8).U16(int(points.size()) - 1).U16(0);
    for (const FontPoint& point : points)
        glyph.bytes.push_back(point.on ? 1 : 0);
    int last = 0;
    for (const FontPoint& point : points)
    {
        glyph.U16(point.x - last);
        last = point.x;
    }
    last = 0;
    for (const FontPoint& point : points)
    {
        glyph.U16(point.y - last);
        last = point.y;
    }
    glyph.bytes.resize((glyph.bytes.size() + 3) & ~size_t(3));
    return glyph.bytes;
}

// 1000 units an em. The last of the advances is that of all the glyphs after it.
xr_vector<u8> font_of(
    const xr_vector<xr_vector<u8>>& glyphs, std::initializer_list<int> advances, const FontWriter& characters)
{
    FontWriter head, across, most, metrics, places, outlines;
    head.Zeros(18).U16(1000).Zeros(30).U16(1).U16(0);
    across.Zeros(4).U16(800).U16(-200).Zeros(26).U16(int(advances.size()));
    most.U32(0x00010000).U16(int(glyphs.size()));
    for (const int advance : advances)
        metrics.U16(advance).U16(0);
    metrics.Zeros((glyphs.size() - advances.size()) * 2);
    for (const auto& glyph : glyphs)
    {
        places.U32(u32(outlines.bytes.size()));
        outlines.bytes.insert(outlines.bytes.end(), glyph.begin(), glyph.end());
    }
    places.U32(u32(outlines.bytes.size()));

    const std::pair<pcstr, const FontWriter*> tables[]{{"cmap", &characters}, {"glyf", &outlines}, {"head", &head},
        {"hhea", &across}, {"hmtx", &metrics}, {"loca", &places}, {"maxp", &most}};
    FontWriter font;
    font.U32(0x00010000).U16(int(std::size(tables))).Zeros(6);
    size_t at = 12 + std::size(tables) * 16;
    for (const auto& [name, table] : tables)
    {
        for (int i = 0; i < 4; ++i)
            font.bytes.push_back(u8(name[i]));
        font.U32(0).U32(u32(at)).U32(u32(table->bytes.size()));
        at += table->bytes.size();
    }
    for (const auto& [name, table] : tables)
        font.bytes.insert(font.bytes.end(), table->bytes.begin(), table->bytes.end());
    return font.bytes;
}

// 'A' is a square, 'B' a ring of curves, U+0416 the square moved and halved, U+0417 is made of itself.
xr_vector<u8> small_font()
{
    // Format 4: two ranges and the last one.
    FontWriter characters;
    characters.U16(0).U16(1).U16(3).U16(1).U32(12);
    characters.U16(4).U16(16 + 3 * 8).U16(0).U16(6).Zeros(6);
    characters.U16('B').U16(0x417).U16(0xFFFF).U16(0);
    characters.U16('A').U16(0x416).U16(0xFFFF);
    characters.U16(1 - 'A').U16(3 - 0x416).U16(1);
    characters.Zeros(6);
    return font_of(
        {
            {},
            one_contour({{100, 0, true}, {100, 700, true}, {800, 700, true}, {800, 0, true}}),
            one_contour({{0, 0, false}, {0, 600, false}, {600, 600, false}, {600, 0, false}}),
            FontWriter{}.U16(-1).Zeros(8).U16(0x000B).U16(1).U16(200).U16(-100).U16(0x2000).bytes,
            FontWriter{}.U16(-1).Zeros(8).U16(0x0022).U16(4).Zeros(2).U16(0x0002).U16(4).Zeros(2).bytes,
        },
        {500, 900, 600}, characters);
}

// As many squares, one a character.
xr_vector<u8> font_of_squares(int first, int count)
{
    FontWriter characters;
    characters.U16(0).U16(1).U16(3).U16(1).U32(12);
    characters.U16(4).U16(16 + 2 * 8).U16(0).U16(4).Zeros(6);
    characters.U16(first + count - 1).U16(0xFFFF).U16(0);
    characters.U16(first).U16(0xFFFF);
    characters.U16(1 - first).U16(1);
    characters.Zeros(4);
    xr_vector<xr_vector<u8>> glyphs(
        size_t(count) + 1, one_contour({{100, 0, true}, {100, 700, true}, {800, 700, true}, {800, 0, true}}));
    glyphs.front().clear();
    return font_of(glyphs, {900}, characters);
}

// The letters of a font of squares, asked for as texts ask for them. A page has room for some eighty.
class SquareLetters
{
    static constexpr int first = 0x4E00;

public:
    static constexpr u32 count = 1600;

    tests::Paper paper;
    tests::Configs configs;
    FontFaces faces;
    FontFace* face{};
    u32 frame{};

    SquareLetters()
    {
        const xr_vector<u8> font = font_of_squares(first, count);
        tests::lay_game_file("fonts\\", "squares.ttf", {reinterpret_cast<const char*>(font.data()), font.size()});
        face = faces.Open("squares");
    }

    void Want(u32 letter) { faces.Want(*face, char16_t(first + letter)); }
    const LetterPicture* Picture(u32 letter)
    {
        bool coming{};
        return faces.Picture(*face, char16_t(first + letter), coming);
    }

    // Draws these and letter 0 every frame until all are there; false when they do not come.
    bool Show(u32 from, u32 to)
    {
        const tests::Stopwatch time;
        while (time.ms() < 20'000.)
        {
            faces.Update(++frame);
            bool all = Picture(0) != nullptr;
            for (u32 letter = from; letter < to; ++letter)
                all &= Picture(letter) != nullptr;
            if (all)
                return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    }
};

bool same_place(const LetterPicture& a, const LetterPicture* b)
{
    return b && a.u1 == b->u1 && a.v1 == b->v1 && a.u2 == b->u2 && a.v2 == b->v2;
}

GlyphOutline outline_of(const TrueTypeFont& font, char32_t character)
{
    GlyphOutline outline;
    font.Outline(font.GlyphOf(character), outline);
    return outline;
}

// What xms_ui_text.ps reads of a texel or between texels: the middle of the three channels, over nought inside.
float field_at(const GlyphField& field, float x, float y)
{
    const float u = (x - field.left) * GlyphField::TexelsAnEm - 0.5f, v = (field.top - y) * GlyphField::TexelsAnEm - 0.5f;
    const float fu = std::floor(u), fv = std::floor(v);
    float channel[3]{};
    for (int i = 0; i < 4; ++i)
    {
        const u32 column = u32(std::clamp(int(fu) + (i & 1), 0, int(field.width) - 1));
        const u32 row = u32(std::clamp(int(fv) + (i >> 1), 0, int(field.height) - 1));
        const float weight = (i & 1 ? u - fu : 1.f - u + fu) * (i >> 1 ? v - fv : 1.f - v + fv);
        const u32 texel = field.texels[row * field.width + column];
        for (int c = 0; c < 3; ++c)
            channel[c] += weight * float(texel >> c * 8 & 0xFF) / 255.f;
    }
    const float middle = std::max(std::min(channel[0], channel[1]), std::min(std::max(channel[0], channel[1]), channel[2]));
    return (middle - 0.5f) * float(GlyphField::Range) / float(GlyphField::TexelsAnEm);
}
} // namespace

TEST(text, a_font_is_read)
{
    TrueTypeFont font;
    pcstr reason = "";
    CHECK(font.Open(small_font(), reason), "%s", reason);
    CHECK(font.GlyphOf('A') == 1 && font.GlyphOf('B') == 2 && font.GlyphOf(0x416) == 3 && font.GlyphOf(0x417) == 4);
    CHECK(!font.GlyphOf('C') && !font.GlyphOf('@') && !font.GlyphOf(0x415) && !font.GlyphOf(0xFFFF) && !font.GlyphOf(0x1F600));
    CHECK_NEAR(font.Ascent(), 0.8f, 1e-5f);
    CHECK_NEAR(font.Descent(), 0.2f, 1e-5f);
    CHECK_NEAR(font.Advance(1), 0.9f, 1e-5f);
    // Glyphs past the metrics have the last advance.
    CHECK_NEAR(font.Advance(4), 0.6f, 1e-5f);

    const GlyphOutline square = outline_of(font, 'A');
    CHECK(square.segments.size() == 4 && square.contours.size() == 1);
    CHECK_NEAR(square.segments[0].from.x, 0.1f, 1e-5f);
    // Four curves between points that the font leaves out.
    const GlyphOutline ring = outline_of(font, 'B');
    CHECK(ring.segments.size() == 4 && ring.segments[0].curve);
    const GlyphOutline halved = outline_of(font, 0x416);
    CHECK(halved.segments.size() == 4);
    CHECK_NEAR(halved.segments[0].from.x, 0.25f, 1e-5f);
    CHECK_NEAR(halved.segments[0].from.y, -0.1f, 1e-5f);
    CHECK(outline_of(font, 0x417).segments.empty());
}

TEST(text, a_spoilt_font_reads_nothing_outside_it)
{
    const xr_vector<u8> whole = small_font();
    pcstr reason = nullptr;
    const auto use = [&](xr_vector<u8> file)
    {
        TrueTypeFont font;
        if (!font.Open(std::move(file), reason))
            return;
        for (const char32_t character : {U'A', U'B', U'\x416', U'\x417'})
        {
            font.Advance(font.GlyphOf(character));
            outline_of(font, character);
        }
    };
    for (size_t size = 0; size < whole.size(); ++size)
        use({whole.begin(), whole.begin() + ptrdiff_t(size)});
    tests::Random random;
    for (int i = 0; i < 20000; ++i)
    {
        xr_vector<u8> file = whole;
        for (u32 k = 1 + random.below(4); k; --k)
            file[random.below(u32(file.size()))] = u8(random.below(256));
        use(std::move(file));
    }
    TrueTypeFont font;
    CHECK(!font.Open({'O', 'T', 'T', 'O'}, reason) && strstr(reason, "CFF"));
}

TEST(text, a_picture_holds_the_shape_and_its_corners)
{
    TrueTypeFont font;
    pcstr reason = "";
    CHECK(font.Open(small_font(), reason), "%s", reason);

    const GlyphField square = DrawGlyphField(outline_of(font, 'A'));
    CHECK(square.width && square.texels.size() == size_t(square.width) * square.height);
    const float close = 0.4f / float(GlyphField::TexelsAnEm);
    int wrong = 0;
    for (float y = -0.05f; y < 0.75f; y += 0.0043f)
        for (float x = 0.05f; x < 0.85f; x += 0.0043f)
        {
            // The box of the letter, corners included, which a field of one channel rounds off.
            const float inside = std::min(std::min(x - 0.1f, 0.8f - x), std::min(y, 0.7f - y));
            if (std::abs(inside) > close)
                wrong += (field_at(square, x, y) > 0.f) != (inside > 0.f);
        }
    CHECK(!wrong, "%d points on the other side", wrong);

    const GlyphField ring = DrawGlyphField(outline_of(font, 'B'));
    // The middles of the curves and the points between them lie on the outline.
    CHECK_NEAR(field_at(ring, 0.f, 0.3f), 0.f, close);
    CHECK_NEAR(field_at(ring, 0.075f, 0.075f), 0.f, close);
    CHECK(field_at(ring, 0.3f, 0.3f) > 0.f && field_at(ring, 0.02f, 0.02f) < 0.f);

    CHECK(!DrawGlyphField({}).width);
}

TEST(text, a_letter_a_text_misses_is_drawn_before_those_asked_ahead)
{
    SquareLetters letters;
    CHECK(letters.face != nullptr);
    if (!letters.face)
        return;
    for (u32 letter = 0; letter < 400; ++letter)
        letters.Want(letter);
    CHECK(!letters.Picture(399));
    CHECK(letters.Show(399, 400));
    const LetterPicture* picture = letters.Picture(399);
    CHECK(picture && picture->u1 * FontFaces::PageSide < 1.f && picture->v1 * FontFaces::PageSide < 1.f);
}

TEST(text, a_picture_made_once_has_all_its_letters)
{
    SquareLetters letters;
    CHECK(letters.face != nullptr);
    if (!letters.face)
        return;
    CHECK(!letters.faces.Finish());
    for (u32 letter = 0; letter < 400; ++letter)
        letters.Want(letter);
    letters.faces.Update(++letters.frame);
    for (u32 letter = 380; letter < 420; ++letter)
        letters.Picture(letter);
    CHECK(letters.faces.Finish());
    for (u32 letter = 380; letter < 420; ++letter)
        CHECK(letters.Picture(letter) != nullptr);
    CHECK(!letters.faces.Finish());
}

TEST(text, pages_of_letters_grow_and_then_go_round)
{
    SquareLetters letters;
    CHECK(letters.face != nullptr);
    if (!letters.face)
        return;
    letters.paper.pages_at_most = FontFaces::PagesAtFirst * 2;
    CHECK(letters.Show(0, 500) && letters.paper.pages.size() == FontFaces::PagesAtFirst);
    if (!letters.Picture(0) || !letters.Picture(300))
        return;
    const LetterPicture always = *letters.Picture(0), once = *letters.Picture(300);

    CHECK(letters.Show(500, 1000) && letters.paper.pages.size() == FontFaces::PagesAtFirst * 2);
    CHECK(same_place(always, letters.Picture(0)) && same_place(once, letters.Picture(300)), "more pages move no letter");

    // There is no room for all: the pages nobody drew from for longest are filled anew.
    for (u32 letter = 1000; letter < SquareLetters::count; letter += 50)
        CHECK(letters.Show(letter, letter + 50));
    CHECK(letters.paper.pages.size() == FontFaces::PagesAtFirst * 2);
    CHECK(same_place(always, letters.Picture(0)), "a letter drawn every frame stays");
    CHECK(!letters.Picture(100), "a letter of a page filled anew is not drawn from it");
    CHECK(letters.Show(100, 101), "and is drawn again when a text needs it");

    // What is drawn in this frame waits in the renderer's list: no letter that comes takes its place.
    xr_vector<std::pair<u32, LetterPicture>> drawn;
    for (u32 letter = 0; letter < SquareLetters::count; ++letter)
        if (const LetterPicture* picture = letters.Picture(letter))
            drawn.emplace_back(letter, *picture);
    CHECK(drawn.size() > 800 && drawn.size() < SquareLetters::count);
    for (int i = 0; i < 100; ++i)
    {
        letters.faces.Update(letters.frame);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    u32 lost = 0;
    for (const auto& [letter, picture] : drawn)
        lost += !same_place(picture, letters.Picture(letter));
    CHECK(!lost, "%u of %zu letters", lost, drawn.size());
    CHECK(letters.paper.neat);
}

TEST(text_bench, a_letter)
{
    TrueTypeFont font;
    pcstr reason = "";
    CHECK(font.Open(small_font(), reason), "%s", reason);
    const GlyphOutline ring = outline_of(font, 'B');
    const tests::Stopwatch watch;
    for (int i = 0; i < 200; ++i)
        CHECK(DrawGlyphField(ring).width);
    printf("    %.2f ms a letter\n", watch.ms() / 200.);
}

#include "graphics/EmoteRenderer.h"
#include "graphics/PagerFamilyEmoji.h"
#include <cassert>
#include <iostream>
#include <set>
#include <string_view>

namespace Emoji = graphics::PagerFamilyEmoji;

static std::string withoutSelectors(std::string_view text)
{
    std::string result;
    for (std::size_t pos = 0; pos < text.size();) {
        if (text.substr(pos, 3) == u8"\uFE0E" || text.substr(pos, 3) == u8"\uFE0F") {
            pos += 3;
        } else {
            result += text[pos++];
        }
    }
    return result;
}

static void checkRemoval(std::string_view prefix, std::string_view suffix)
{
    std::string draft(prefix);
    draft.append(suffix);
    Emoji::eraseLast(draft);
    assert(draft == prefix);
}

int main()
{
    constexpr std::string_view expectedFavorites[] = {u8"👍", u8"❤️", u8"😊", u8"😂", u8"👋", u8"🙏", u8"✅", u8"🏠"};
    const auto &favorites = Emoji::pageAt(0);
    assert(favorites.count == std::size(expectedFavorites));
    for (std::size_t i = 0; i < favorites.count; ++i)
        assert(favorites.entries[i].utf8 == expectedFavorites[i]);

    std::set<std::string> codepoints;
    std::set<std::string> labels;
    for (std::size_t pageIndex = 0; pageIndex < Emoji::pageCount(); ++pageIndex) {
        const auto &page = Emoji::pageAt(pageIndex);
        assert(*page.category && page.entries && page.count && page.count <= 8);
        for (std::size_t i = 0; i < page.count; ++i) {
            const auto &emoji = page.entries[i];
            const std::string glyph(emoji.utf8);
            std::size_t matched = 0;
            const auto *stock = graphics::EmoteRenderer::findEmoteAt(glyph, 0, matched);
            assert(stock && stock->bitmap && stock->width && stock->height && matched == glyph.size());
            assert(codepoints.insert(withoutSelectors(glyph)).second);
            assert(*emoji.label && labels.insert(emoji.label).second);
            checkRemoval("check ", glyph);

            std::string draft("x");
            const auto capacity = draft.size() + glyph.size();
            assert(!Emoji::append(draft, emoji, capacity - 1) && draft == "x");
            assert(Emoji::append(draft, emoji, capacity) && draft == "x" + glyph);
            assert(!Emoji::append(draft, emoji, capacity) && draft == "x" + glyph);
        }
    }
    assert(Emoji::pageAt(Emoji::pageCount()).count == 0);
    std::set<std::string> stockCodepoints;
    for (int i = 0; i < graphics::numEmotes; ++i)
        stockCodepoints.insert(withoutSelectors(graphics::emotes[i].label));
    assert(codepoints == stockCodepoints);

    checkRemoval("", "");
    checkRemoval("a", "b");
    checkRemoval("a", u8"é");
    checkRemoval(u8"é", u8"日");
    checkRemoval("a", u8"🦄");
    checkRemoval("a", u8"👍🏻");
    checkRemoval("a", u8"👍🏿");
    checkRemoval("a", u8"👍\uFE0F🏽");
    checkRemoval("a", u8"👋🏾\uFE0E");
    checkRemoval("a", u8"✌️🏼");
    checkRemoval("a", u8"←\uFE0E");
    checkRemoval("a", u8"❤️");
    checkRemoval("a", u8"❤");
    checkRemoval(u8"🏠", u8"❤️");
    checkRemoval(u8"👍🏽", "a");
    checkRemoval(u8"🦄", u8"\uFE0F"); // A selector after an unsupported code point is separate.
    std::string full("already full");
    assert(!Emoji::append(full, favorites.entries[0], 0) && full == "already full");
    assert(!Emoji::append(full, {nullptr, "Missing"}, 100) && full == "already full");
    assert(!Emoji::append(full, {"", "Empty"}, 100) && full == "already full");

    std::cout << codepoints.size() << " stock emoji and UTF-8 editing checks passed.\n";
}

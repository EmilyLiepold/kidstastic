#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

using String = std::string;
enum OLEDDISPLAY_COLOR { BLACK, WHITE, INVERSE };
enum OLEDDISPLAY_TEXT_ALIGNMENT { TEXT_ALIGN_LEFT, TEXT_ALIGN_RIGHT, TEXT_ALIGN_CENTER, TEXT_ALIGN_CENTER_BOTH };
struct OLEDDisplayUiState {};

#include "OLEDDisplayFonts.h"
#include "graphics/ScreenFonts.h"

struct Glyph {
    uint8_t width = 0;
    uint8_t bytes = 0;
    const uint8_t *bits = nullptr;
};

inline Glyph glyphFor(const uint8_t *font, unsigned char character)
{
    if (character < font[2] || character - font[2] >= font[3])
        character = '?';
    const auto *entry = font + 4 + 4 * (character - font[2]);
    if (entry[2] == 0)
        return {entry[3], 0, nullptr};
    const auto offset = 256 * entry[0] + entry[1];
    return {entry[3], entry[2], font + 4 + 4 * font[3] + offset};
}

template <typename WritePixel>
void emitFontBits(const uint8_t *font, const std::string &text, WritePixel &&write)
{
    const int pages = (font[1] + 7) / 8;
    int cursor = 0;
    for (const unsigned char character : text) {
        const auto glyph = glyphFor(font, character);
        for (int i = 0; i < glyph.bytes; ++i) {
            for (int bit = 0; bit < 8; ++bit) {
                const int y = 8 * (i % pages) + bit;
                if (y < font[1] && (glyph.bits[i] & (1 << bit)))
                    write(cursor + i / pages, y);
            }
        }
        cursor += glyph.width;
    }
}

struct DrawOperation {
    std::string kind;
    int x, y, w, h;
    std::string text;
};

class OLEDDisplay {
  public:
    int getWidth() const { return 480; }
    int getHeight() const { return 222; }
    std::vector<DrawOperation> operations;
    std::vector<uint16_t> pixels = std::vector<uint16_t>(getWidth() * getHeight());

    void setFont(const uint8_t *font) { font_ = font; }
    void setTextAlignment(OLEDDISPLAY_TEXT_ALIGNMENT alignment) { alignment_ = alignment; }
    void setColor(OLEDDISPLAY_COLOR color) { color_ = color; }
    void clear() { std::fill(pixels.begin(), pixels.end(), 0); }

    uint16_t getStringWidth(const char *text, uint16_t length, bool = false) const {
        uint16_t widest = 0;
        uint16_t line = 0;
        for (int i = 0; i < length; ++i) {
            if (text[i] == '\n') {
                widest = std::max(line, widest);
                line = 0;
            } else {
                line += glyphFor(font_, static_cast<unsigned char>(text[i])).width;
            }
        }
        return std::max(line, widest);
    }
    uint16_t getStringWidth(const String &text) const { return getStringWidth(text.c_str(), text.size(), true); }
    uint16_t drawString(int x, int y, const String &text) {
        const int textWidth = getStringWidth(text);
        if (alignment_ == TEXT_ALIGN_RIGHT)
            x -= textWidth;
        if (alignment_ == TEXT_ALIGN_CENTER || alignment_ == TEXT_ALIGN_CENTER_BOTH)
            x -= textWidth / 2;
        if (alignment_ == TEXT_ALIGN_CENTER_BOTH)
            y -= font_[1] / 2;
        operations.push_back({"text", x, y, textWidth, font_[1], text});
        emitFontBits(font_, text, [this, x, y](int gx, int gy) { setPixel(x + gx, y + gy); });
        return text.size();
    }

    void setPixel(int x, int y) {
        if (x < 0 || y < 0 || x >= getWidth() || y >= getHeight())
            return;
        auto &pixel = pixels[y * getWidth() + x];
        if (color_ == INVERSE)
            pixel ^= 0xffff;
        else
            pixel = color_ == WHITE ? 0xffff : 0;
    }
    void drawHorizontalLine(int x, int y, int w) {
        for (int i = x; i < x + w; ++i)
            setPixel(i, y);
    }
    void drawVerticalLine(int x, int y, int h) {
        for (int j = y; j < y + h; ++j)
            setPixel(x, j);
    }
    void drawXbm(int left, int top, int width, int height, const uint8_t *bitmap) {
        const int stride = (width + 7) / 8;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                if (bitmap[y * stride + x / 8] & (1U << (x % 8)))
                    setPixel(left + x, top + y);
            }
        }
    }
    void drawRect(int x, int y, int w, int h) {
        operations.push_back({"border", x, y, w, h, {}});
        drawHorizontalLine(x, y, w);
        drawHorizontalLine(x, y + h - 1, w);
        drawVerticalLine(x, y, h);
        drawVerticalLine(x + w - 1, y, h);
    }
    void fillRect(int x, int y, int w, int h) {
        operations.push_back({"fill", x, y, w, h, {}});
        for (int j = y; j < y + h; ++j)
            drawHorizontalLine(x, j, w);
    }

  private:
    const uint8_t *font_ = FONT_SMALL;
    OLEDDISPLAY_COLOR color_ = WHITE;
    OLEDDISPLAY_TEXT_ALIGNMENT alignment_ = TEXT_ALIGN_LEFT;
};

namespace graphics::MessageRenderer
{
inline std::vector<std::string> generateLines(OLEDDisplay *display, const char *heading, const char *text, int width)
{
    std::vector<std::string> lines;
    if (heading && *heading)
        lines.emplace_back(heading);
    std::string line, word;
    for (const char *cursor = text; *cursor; ++cursor) {
        if (*cursor == '\n') {
            line += word;
            if (!line.empty())
                lines.push_back(line);
            line.clear();
            word.clear();
        } else if (*cursor == ' ') {
            line += word + ' ';
            word.clear();
        } else {
            word += *cursor;
            if (display->getStringWidth(line + word) > width) {
                if (!line.empty())
                    lines.push_back(line);
                line = word;
                word.clear();
            }
        }
    }
    line += word;
    if (!line.empty())
        lines.push_back(line);
    return lines;
}
}

namespace graphics::UIRenderer
{
inline std::string truncateStringWithEmotes(OLEDDisplay *display, const std::string &text, int width)
{
    if (display->getStringWidth(text) <= width)
        return text;
    auto shortened = text;
    while (!shortened.empty() && display->getStringWidth(shortened + "...") > width)
        shortened.pop_back();
    return shortened + "...";
}
}

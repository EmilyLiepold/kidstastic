from pathlib import Path
import sys


def method(source, signature):
    start = source.index(signature)
    body = source.index("{", start)
    depth = 1
    end = body + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


def section(source, start, end):
    start = source.index(start)
    return source[start : source.index(end, start)]


firmware, display = map(Path, sys.argv[1:])
screen = (firmware / "graphics/Screen.cpp").read_text()
header = (firmware / "graphics/Screen.h").read_text()
library = display.read_text()

for signature in ("void OLEDDisplayUi::setTargetFPS(", "int16_t OLEDDisplayUi::update(",
                  "void OLEDDisplayUi::resetState(", "void OLEDDisplayUi::setFrames("):
    print(method(library, signature))
for signature in ("void Screen::requestFamilyInputFrame(", "void Screen::updateFamilyInputFrame(",
                  "int Screen::handleStatusUpdate(", "int Screen::handleUIFrameEvent(", "void Screen::setFrameImmediateDraw("):
    print(method(screen, signature))
if "bool Screen::isFamilyFrameUncovered()" in screen:
    print(method(screen, "bool Screen::isFamilyFrameUncovered()"))
print(method(header, "void runNow()").replace("void runNow()", "void Screen::runNow()", 1))

print("uint32_t Screen::step() {")
refresh = screen.index("    const bool wasCovered")
branch = screen.rindex("#ifdef PAGER_FAMILY_UI", 0, refresh)
print(screen[branch:screen.index("    // Switch to a low framerate", refresh)])
print(section(screen, "    const uint32_t normalDelay =", "\n}"))
print("}")

print("void Screen::input(const InputEvent *event) {")
print(section(screen, "    if (showingNormalScreen && !error_code && graphics::PagerFamilyUI::handleInputEvent",
              "    // Keep stock shortcuts"))
print("}")

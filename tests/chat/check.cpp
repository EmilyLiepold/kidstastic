#include "configuration.h"
#include "graphics/PagerFamilyAlerts.h"
#include "graphics/PagerFamilyChatHistory.h"
#include "graphics/PagerFamilyHistoryStore.h"
#include "graphics/PagerFamilyChatView.h"
#include "graphics/PagerFamilyEmoji.h"
#include "graphics/PagerFamilyHome.h"
#include "graphics/PagerFamilyLocation.h"
#include "graphics/PagerFamilyReminder.h"
#include "graphics/PagerFamilyUI.h"
#include "graphics/TFTDisplay.h"
#include "input/PagerSelectPress.h"
#ifndef CONTROLLER_ONLY
#include "graphics/EmoteRenderer.h"
#include "graphics/PagerFamilyEmojiArt.h"
#endif
#include "mesh/Channels.h"

#include <array>
#include <cassert>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string_view>
#include <utility>

using namespace graphics::PagerFamilyChatView;
namespace ui = graphics::PagerFamilyUI;
namespace alerts = graphics::PagerFamilyAlerts;
namespace brightness = graphics::PagerFamilyBrightness;
namespace emoji = graphics::PagerFamilyEmoji;
namespace home = graphics::PagerFamilyHome;
namespace location = graphics::PagerFamilyLocation;
namespace reminder = graphics::PagerFamilyReminder;
namespace history = graphics::PagerFamilyHistoryStore;
namespace historyCodec = graphics::PagerFamilyChatHistory;

NodeDB db;
NodeDB *nodeDB = &db;
FakeConfig config;
FakeOwner owner;
uint32_t nowMs = 100;
graphics::Screen fakeScreen;
graphics::Screen *screen = &fakeScreen;
PowerStatus fakePower;
PowerStatus *powerStatus = &fakePower;
MessageStore messageStore;
CannedMessageModule fakeCanned;
CannedMessageModule *cannedMessageModule = &fakeCanned;
Channels channels;

bool useHistory = false;
unsigned historyWrites = 0;
history::Bytes archiveScope, archiveMessages;

history::Bytes historyScope()
{
    // The host UI harness models a single authenticated file. Production tests
    // exercise the actual store separately.
    assert(!owner.is_licensed && channels.slots[2].role != meshtastic_Channel_Role_DISABLED);
    const auto &key = channels.slots[2].settings.psk;
    assert(key.size == 16 || key.size == 32);
    return {key.bytes, key.bytes + key.size};
}

bool history::load(Record record, Bytes &bytes)
{
    assert(record == Record::Messages);
    if (!useHistory || archiveMessages.empty() || archiveScope != historyScope())
        return false;
    bytes = archiveMessages;
    return true;
}

bool history::save(Record record, const Bytes &bytes)
{
    assert(record == Record::Messages);
    if (!useHistory)
        return false;
    archiveScope = historyScope();
    archiveMessages = bytes;
    ++historyWrites;
    return true;
}

alerts::Mode savedMode = alerts::Mode::Vibrate;
bool failSettings = false;
int saveAttempts = 0;
alerts::Mode alerts::getMode() { return savedMode; }
bool alerts::setMode(Mode mode)
{
    ++saveAttempts;
    if (failSettings)
        return false;
    savedMode = mode;
    return true;
}

brightness::Mode savedBrightness = brightness::Mode::Normal;
brightness::State activeBrightness;
bool failBrightnessSave = false;
brightness::Mode brightness::getMode() { return savedBrightness; }
brightness::State brightness::current() { return activeBrightness; }
bool brightness::setMode(Mode mode)
{
    if (failBrightnessSave)
        return false;
    savedBrightness = mode;
    return true;
}

std::vector<std::pair<uint32_t, bool>> reminderReceipts;
unsigned reminderReads = 0;
uint32_t reminderInputGeneration = 0;
uint32_t reminder::inputGeneration() { return reminderInputGeneration; }
void reminder::onAcceptedMessage(const meshtastic_MeshPacket &packet, bool visibleBeforeArrival)
{
    reminderReceipts.emplace_back(packet.id, visibleBeforeArrival);
}
void reminder::onConversationRead() { ++reminderReads; }

bool sharing = false;
bool failShareSave = false;
bool ownFresh = false;
bool locationTimeReady = true;
location::ReceiveStatus receiveState = location::ReceiveStatus::Waiting;
int receiveQueries = 0;
uint32_t navigationReads = 0;
uint32_t homeRead = 0, membersRead = 0;

FamilyGpsSnapshot getFamilyGpsSnapshot()
{
    FamilyGpsSnapshot sample;
    sample.ageMs = ++navigationReads;
    sample.nowUtc = locationTimeReady ? 1 : 0;
    return sample;
}
location::ShareStatus previewStatus = location::ShareStatus::Ready;
location::ShareStatus sentStatus = location::ShareStatus::Queued;
uint32_t previewAge = 4062;
uint32_t attachedToText = 0;
int attachments = 0;
std::vector<bool> findingChanges;
std::vector<location::FamilyMember> fixes;
size_t locationWindowCapacity = 0;
std::map<uint32_t, location::ShareStatus> radioStatuses;
std::vector<uint32_t> radioQueries;

bool location::shareEnabled() { return sharing; }
bool location::setShareEnabled(bool enabled)
{
    if (failShareSave)
        return false;
    sharing = enabled;
    return true;
}
location::ShareStatus location::preview(int channel, uint32_t *ageMs)
{
    assert(channel == 2);
    if (ageMs)
        *ageMs = sharing && previewStatus == ShareStatus::Ready ? previewAge : UINT32_MAX;
    return sharing ? previewStatus : ShareStatus::Off;
}
uint64_t location::shareScope(int channel)
{
    assert(channel == 2);
    return sharing ? 61 : 0;
}
location::ShareStatus location::shareAfterText(int channel, uint64_t scope, uint32_t textId)
{
    assert(channel == 2 && textId > 0 && textId == 90 + fakeCanned.sent.size());
    if (!sharing) {
        assert(scope == 0);
        return ShareStatus::Off;
    }
    assert(scope == 61);
    ++attachments;
    attachedToText = textId;
    if (sentStatus == ShareStatus::Queued)
        radioStatuses.emplace(textId, ShareStatus::Queued);
    return sentStatus;
}
location::ShareStatus location::transmissionStatus(uint32_t textId)
{
    radioQueries.push_back(textId);
    return radioStatuses.at(textId);
}
location::MemberWindow location::listWindow(FamilyMember *members, size_t capacity, size_t requestedOffset,
                                            const FamilyGpsSnapshot &sample)
{
    membersRead = sample.ageMs;
    locationWindowCapacity = capacity;
    const size_t count = std::min(capacity, fixes.size());
    const size_t offset = std::min(requestedOffset, fixes.size() - count);
    std::copy_n(fixes.begin() + offset, count, members);
    if (fixes.empty())
        ++receiveQueries;
    return {fixes.size(), offset, count, ownFresh, sample.nowUtc != 0, fixes.empty() ? receiveState : ReceiveStatus::Waiting};
}
void location::setFinding(bool finding) { findingChanges.push_back(finding); }
home::Fix localHomeFix = home::Fix::NoFix;
int savedHomeRevision = 0;
int homeSaveCalls = 0;
int homeClearCalls = 0;
bool homeSaveFails = false;
bool homeClearFails = false;
uint32_t homeRangeMeters = 0;

home::Status home::view(const FamilyGpsSnapshot &sample)
{
    homeRead = sample.ageMs;
    const bool saved = savedHomeRevision != 0;
    const bool distance = saved && localHomeFix == Fix::Ready;
    const bool nearby = distance && homeRangeMeters <= 15;
    return {saved, localHomeFix, distance, nearby, distance ? homeRangeMeters : 0, distance && !nearby ? "NW" : ""};
}

home::SaveResult home::saveCurrent()
{
    ++homeSaveCalls;
    switch (localHomeFix) {
    case Fix::NoFix:
        return SaveResult::NoFix;
    case Fix::Stale:
        return SaveResult::Stale;
    case Fix::Disabled:
        return SaveResult::Disabled;
    case Fix::Ready:
        if (homeSaveFails)
            return SaveResult::Failed;
        savedHomeRevision = homeSaveCalls;
        homeRangeMeters = 0;
        return SaveResult::Saved;
    }
    return SaveResult::Failed;
}

bool home::clear()
{
    ++homeClearCalls;
    if (homeClearFails)
        return false;
    savedHomeRevision = 0;
    return true;
}

struct FrameSnapshot {
    Page page{};
    std::deque<ChatMessage> messages;
    std::vector<std::string> presets;
    std::string draft;
    int selected{};
    int scroll{};
    int maxScroll{};
    bool follow{};
    bool unread{};
    bool failed{};
    int alertMode{};
    bool settingsFailed{};
    int batteryPercent = -1;
    bool charging = false;
    bool sharing = false;
    LocationStatus location = LocationStatus::Off;
    std::vector<LocationRow> locations;
    bool ownFresh = false;
    uint32_t gpsFixAgeMs = UINT32_MAX;
    bool locationTimeReady = true;
    location::ReceiveStatus receiveStatus = location::ReceiveStatus::Waiting;
    size_t emojiPage = 0;
    bool emojiFull = false;
    graphics::PagerFamilyHome::Status home{};
    std::string homeDistance;
    HomeAction homeAction = HomeAction::Save;
    HomeIssue homeIssue = HomeIssue::None;
    size_t locationTotal = 0;
    brightness::Mode brightnessMode = brightness::Mode::Normal;
} snapshot;

namespace graphics::PagerFamilyChatView
{
#ifndef CONTROLLER_ONLY
int drawFirmwarePixels(OLEDDisplay *display, int16_t x, int16_t y, const Frame &frame);
#endif
int drawFrame(OLEDDisplay *display, int16_t x, int16_t y, const Frame &frame)
{
#ifdef CONTROLLER_ONLY
    int height = 0;
    if (frame.page == Page::Chat && !frame.showStockOverlay) {
        for (auto &message : frame.messages) {
            message.heightPx = 39 + 19 * (message.text.size() / 42 +
                                          std::count(message.text.begin(), message.text.end(), '\n'));
            height += message.heightPx;
        }
    }
    const int maxScroll = std::max(0, height - 120);
    (void)display;
    (void)x;
    (void)y;
#else
    const int maxScroll = drawFirmwarePixels(display, x, y, frame);
#endif
    std::vector<LocationRow> locations;
    if (frame.locations)
        locations.assign(frame.locations->rows.begin(), frame.locations->rows.begin() + frame.locations->window.count);
    snapshot = {frame.page, frame.messages, frame.presets, frame.draft, frame.selected,
                frame.scrollY, maxScroll, frame.followLatest, frame.unread, frame.sendFailed,
                frame.alertMode, frame.settingsFailed, frame.batteryPercent, frame.charging, frame.shareLocation, frame.location,
                std::move(locations), frame.ownLocationFresh, frame.gpsFixAgeMs,
                frame.locationTimeReady, frame.receiveStatus, frame.emojiPage, frame.emojiFull,
                frame.home, frame.homeDistance, frame.homeAction, frame.homeIssue,
                frame.locations ? frame.locations->window.total : 0, frame.brightnessMode};
    return maxScroll;
}
}

#ifndef CONTROLLER_ONLY
#include "check-display.h"
DisplayReplay replay;
#endif

TFTDisplay display;

void draw(bool presented = true)
{
    display.usesFamilyFrame = false;
    display.operations.clear();
    const auto before = navigationReads;
    ui::drawFrame(&display, nullptr, 0, 0);
    if (snapshot.page == Page::FindFamily)
        assert(navigationReads == before + 1 && homeRead == navigationReads && membersRead == navigationReads);
    if (presented)
        ui::onFramePresented();
#ifndef CONTROLLER_ONLY
    assert(display.usesFamilyFrame == !fakeScreen.overlayShowing);
    if (display.usesFamilyFrame)
        replay.show(display.pixels);
    else
        replay.force = true;
#endif
}

void draw(Page page)
{
    draw();
    assert(snapshot.page == page);
}

void input(input_broker_event event, unsigned char key = 0, uint32_t physicalPressId = 0)
{
    assert(ui::handleInputEvent({"TLoRaPager", event, key, 0, 0, physicalPressId}));
}

void type(const std::string &text)
{
    for (const auto key : text)
        input(INPUT_BROKER_ANYKEY, key);
}

void next(int steps = 1)
{
    for (int i = 0; i < steps; ++i)
        input(INPUT_BROKER_USER_PRESS);
}

void previous(int steps = 1)
{
    for (int i = 0; i < steps; ++i)
        input(INPUT_BROKER_ALT_PRESS);
}

void select()
{
    input(INPUT_BROKER_SELECT, 0, PagerSelectPress::issue());
}

meshtastic_MeshPacket packet(const std::string &message)
{
    static uint32_t id = 200;
    meshtastic_MeshPacket packet;
    packet.id = id++;
    assert(message.size() <= sizeof(packet.decoded.payload.bytes));
    packet.decoded.payload.size = message.size();
    std::memcpy(packet.decoded.payload.bytes, message.data(), message.size());
    return packet;
}

void incoming(const std::string &message)
{
    ui::onFamilyMessage(packet(message));
}

void enableFamily()
{
    auto &settings = channels.slots[2];
    settings.role = meshtastic_Channel_Role_SECONDARY;
    settings.has_settings = true;
    std::strcpy(settings.settings.name, "Family");
    settings.settings.psk.size = 16;
    settings.settings.psk.bytes[0] = 51;
    draw(Page::Chat);
}

#ifndef CONTROLLER_ONLY
constexpr uint16_t paper = COLOR565(34, 29, 57);
constexpr uint16_t ink = COLOR565(255, 240, 228);
constexpr uint16_t secondaryInk = COLOR565(213, 206, 230);
constexpr uint16_t rule = COLOR565(98, 93, 121);
constexpr uint16_t barInk = COLOR565(48, 41, 75);
constexpr uint16_t accentInk = COLOR565(206, 193, 255);
constexpr uint16_t focusInk = COLOR565(72, 62, 98);
constexpr uint16_t peachInk = COLOR565(255, 199, 160);

uint16_t pixelAt(int x, int y)
{
    return display.pixels.at(y * display.getWidth() + x);
}

struct Position {
    int x, y;
    bool operator==(const Position &other) const { return x == other.x && y == other.y; }
};

std::optional<Position> shapePosition(std::vector<Position> ink, std::optional<uint16_t> expectedInk = std::nullopt)
{
    int minX = 480, minY = 222, maxX = 0, maxY = 0;
    for (const auto &point : ink) {
        minX = std::min(minX, point.x);
        minY = std::min(minY, point.y);
        maxX = std::max(maxX, point.x);
        maxY = std::max(maxY, point.y);
    }
    assert(!ink.empty());
    const int boxWidth = maxX - minX + 1;
    const int boxHeight = maxY - minY + 1;
    std::vector<bool> pixels(boxWidth * boxHeight, false);
    for (auto &pixel : ink) {
        pixel.x -= minX;
        pixel.y -= minY;
        pixels[pixel.y * boxWidth + pixel.x] = true;
    }
    std::vector<Position> spaces;
    for (int y = 0; y < boxHeight; ++y)
        for (int x = 0; x < boxWidth; ++x)
            if (!pixels[y * boxWidth + x])
                spaces.push_back({x, y});
    const auto stride = display.getWidth();
    for (int y = 0; y <= display.getHeight() - boxHeight; ++y) {
        for (int x = 0; x <= stride - boxWidth; ++x) {
            const auto base = display.pixels.begin() + y * stride + x;
            const auto color = *(base + ink.front().y * stride + ink.front().x);
            if (expectedInk && color != *expectedInk)
                continue;
            const auto sameColor = [&](const Position &point) { return *(base + point.y * stride + point.x) == color; };
            if (std::all_of(ink.begin(), ink.end(), sameColor) && std::none_of(spaces.begin(), spaces.end(), sameColor))
                return Position{x, y};
        }
    }
    return std::nullopt;
}

std::optional<Position> textPosition(const std::string &label, const uint8_t *font,
                                     std::optional<uint16_t> expectedInk = std::nullopt)
{
    std::vector<Position> ink;
    emitFontBits(font, label, [&](int x, int y) { ink.push_back({x, y}); });
    return shapePosition(std::move(ink), expectedInk);
}

std::vector<uint16_t> footerPixels(int left, int right)
{
    std::vector<uint16_t> pixels;
    for (int y = 187; y < 222; ++y)
        for (int x = left; x < right; ++x)
            pixels.push_back(pixelAt(x, y));
    return pixels;
}

bool footerIsBlank(int left, int right)
{
    const auto pixels = footerPixels(left, right);
    return std::all_of(pixels.begin(), pixels.end(), [](uint16_t pixel) { return pixel == barInk; });
}

void assertFooterHasNoInstructions()
{
    const std::array<std::string, 5> oldInstructions{
        "Turn wheel to scroll", "Turn wheel to choose", "Press wheel to reply", "Backspace to", "Enter to review",
    };
    for (const auto &text : oldInstructions)
        assert(!textPosition(text, FONT_SMALL_LOCAL));
}

std::optional<Position> emotePosition(const graphics::Emote &emote, int size = 0)
{
    std::vector<Position> ink;
    const int stride = (emote.width + 7) / 8;
    const int extent = std::max(emote.width, emote.height);
    const int width = size ? size * emote.width / extent : emote.width;
    const int height = size ? size * emote.height / extent : emote.height;
    for (int y = 0; y < height; ++y) {
        const int sourceY = y * emote.height / height;
        for (int x = 0; x < width; ++x) {
            const int sourceX = x * emote.width / width;
            if (emote.bitmap[sourceY * stride + sourceX / 8] & (1U << (sourceX % 8)))
                ink.push_back({x, y});
        }
    }
    return shapePosition(std::move(ink));
}

void writePreview(const char *name)
{
    std::ofstream out(name, std::ios::binary);
    out << "P6\n" << display.getWidth() << ' ' << display.getHeight() << "\n255\n";
    for (const uint16_t pixel : display.pixels) {
        const std::array<uint8_t, 3> rgb{static_cast<uint8_t>(255 * (pixel >> 11) / 31),
                                         static_cast<uint8_t>(255 * ((pixel >> 5) & 63) / 63),
                                         static_cast<uint8_t>(255 * (pixel & 31) / 31)};
        out.write(reinterpret_cast<const char *>(rgb.data()), rgb.size());
    }
}
#endif

void checkFilteringAndAlignment()
{
    draw(Page::Setup);
#ifndef CONTROLLER_ONLY
    assert(!textPosition("Private", FONT_SMALL_LOCAL));
#endif
    select();
    draw(Page::Setup);
    enableFamily();
    const int baseline = fakeScreen.wakeRequests;
    auto wrongChannel = packet("Other channel message");
    wrongChannel.channel = 0;
    ui::onFamilyMessage(wrongChannel);
    auto direct = packet("Direct packet");
    direct.to = db.getNodeNum();
    ui::onFamilyMessage(direct);
    auto pki = packet("PKI packet");
    pki.pki_encrypted = true;
    ui::onFamilyMessage(pki);
    auto own = packet("Duplicate of our own send");
    own.from = db.getNodeNum();
    ui::onFamilyMessage(own);
    incoming("   ");
    draw(Page::Chat);
    assert(snapshot.messages.empty() && fakeScreen.wakeRequests == baseline);
#ifndef CONTROLLER_ONLY
    assertFooterHasNoInstructions();
    const auto emptyLeft = footerPixels(12, 230);
    assert(footerIsBlank(12, 230));
    assert(textPosition("Reply", FONT_MEDIUM_LOCAL));
#endif
    incoming("First inbound");
    draw(Page::Chat);
    assert(snapshot.messages.size() == 1 && snapshot.messages.front().sender == "Alex");
    assert(fakeScreen.wakeRequests == baseline + 1);

    select();
    draw(Page::Reply);
    assert(snapshot.selected == 0);
#ifndef CONTROLLER_ONLY
    writePreview("reply.ppm");
#endif
    select();
    draw(Page::Quick);
    assert(snapshot.presets.size() == 3);
    next();
    select();
    draw(Page::Confirm);
    assert(snapshot.draft == "On my way" && snapshot.selected == 1);
    previous();
    draw(Page::Confirm);
    assert(snapshot.selected == 0);
    select();
    draw(Page::Quick);
    assert(fakeCanned.sent.empty());
    select();
    input(INPUT_BROKER_BACK);
    draw(Page::Quick);
    select();
    previous();
    select();
    draw(Page::Confirm);
    assert(snapshot.draft == "On my way" && snapshot.selected == 1 && fakeCanned.sent.empty());
    select();
    draw(Page::Chat);
    assert(fakeCanned.sent == std::vector<std::string>{"On my way"});
    assert(fakeCanned.dest == NODENUM_BROADCAST && fakeCanned.channel == 2);
    assert(snapshot.messages.size() == 2 && snapshot.messages.back().delivery == Delivery::Pending);
    ui::onDelivery(92, true);
    draw(Page::Chat);
    assert(snapshot.messages.back().delivery == Delivery::Pending);
    ui::onDelivery(91, true);
    draw(Page::Chat);
    assert(snapshot.messages.back().delivery == Delivery::Relayed);
#ifndef CONTROLLER_ONLY
    const auto gotText = textPosition("First inbound", FONT_MEDIUM_LOCAL, ink);
    const auto sentText = textPosition("On my way", FONT_MEDIUM_LOCAL, ink);
    assert(gotText && sentText && gotText->x >= 111 && gotText->x < 117 && std::abs(sentText->x - gotText->x) < 4);
    assert(sentText->y > gotText->y);
    const auto sender = textPosition("Alex", FONT_MEDIUM_LOCAL, ink);
    const auto self = textPosition("You", FONT_MEDIUM_LOCAL, ink);
    assert(sender && sender->x >= 16 && sender->x < 22 && std::abs(sender->y - gotText->y) < 4);
    assert(self && std::abs(self->x - sender->x) < 4 && std::abs(self->y - sentText->y) < 4);
    const auto title = textPosition("Family", FONT_LARGE_LOCAL, ink);
    const auto privateLabel = textPosition("Private", FONT_SMALL_LOCAL, secondaryInk);
    assert(title && title->x >= 12 && title->x < 20 && title->y < 24);
    assert(privateLabel && privateLabel->x > title->x + 70 && privateLabel->y < 43);
    assert(!textPosition("Private channel", FONT_SMALL_LOCAL));
    assert(pixelAt(240, 42) == barInk && pixelAt(240, 43) == rule && pixelAt(240, 44) == paper);
    const auto status = textPosition("Text relayed on mesh", FONT_SMALL_LOCAL, secondaryInk);
    assert(status && std::abs(status->x - sentText->x) < 4 && status->y > sentText->y);
    const auto reply = textPosition("Reply", FONT_MEDIUM_LOCAL, paper);
    assert(reply && reply->x > 350 && reply->y > 186);
    assert(pixelAt(360, 208) == accentInk);
    assert(footerPixels(12, 230) == emptyLeft);
    for (const auto *label : {"From Alex", "From you", "Received", "Sent", "Quick reply"}) {
        assert(!textPosition(label, FONT_LARGE_LOCAL));
        assert(!textPosition(label, FONT_MEDIUM_LOCAL));
        assert(!textPosition(label, FONT_SMALL_LOCAL));
    }
    assert(pixelAt(8, gotText->y) == paper && pixelAt(450, gotText->y) == paper);
    assert(pixelAt(7, sentText->y) == paper && pixelAt(8, sentText->y) == accentInk);
    assert(pixelAt(11, sentText->y) == accentInk && pixelAt(12, sentText->y) == focusInk && pixelAt(450, sentText->y) == focusInk);
    assert(!textPosition("NEW", FONT_SMALL_LOCAL));
    writePreview("chat.ppm");
#endif
}

void checkScrollingAndLayout()
{
    channels.slots[2].settings.psk.bytes[0]++;
    draw(Page::Chat);
    const std::string longLine =
        "Oldest marker\nThis has many rows of text and wraps normally too.\n"
        "Row three\nRow four\nRow five\nRow six\nRow seven\nRow eight\nLast part here";
    incoming(longLine);
    incoming("Middle marker");
    incoming("Latest marker");
    draw(Page::Chat);
    draw(Page::Chat);
    assert(snapshot.follow && snapshot.maxScroll > 52 && snapshot.scroll == snapshot.maxScroll);
    assert(snapshot.messages.front().heightPx > 150);
#ifndef CONTROLLER_ONLY
    assert(textPosition("Latest marker", FONT_MEDIUM_LOCAL));
    assert(!textPosition("Oldest marker", FONT_MEDIUM_LOCAL));
    assertFooterHasNoInstructions();
    const auto scrollingCue = footerPixels(12, 32);
    assert(std::count(scrollingCue.begin(), scrollingCue.end(), secondaryInk) > 12);
    assert(pixelAt(22, 204) == barInk);
    assert(pixelAt(22, 197) == secondaryInk && pixelAt(15, 204) == secondaryInk);
    assert(pixelAt(22, 211) == secondaryInk && pixelAt(28, 201) == secondaryInk);
    assert(footerIsBlank(32, 230));
    const auto reply = textPosition("Reply", FONT_MEDIUM_LOCAL);
    assert(reply && reply->y > 186);
#endif
    previous(2);
    draw(Page::Chat);
    assert(!snapshot.follow && snapshot.scroll == snapshot.maxScroll - 52);
#ifndef CONTROLLER_ONLY
    assert(textPosition("Last part here", FONT_MEDIUM_LOCAL));
    assert(textPosition("Reply", FONT_MEDIUM_LOCAL) == reply);
#endif
    previous(20);
    draw(Page::Chat);
    assert(!snapshot.follow && snapshot.scroll == 0);
#ifndef CONTROLLER_ONLY
    const auto oldest = textPosition("Oldest marker", FONT_MEDIUM_LOCAL);
    assert(oldest && pixelAt(8, oldest->y) == accentInk);
    assert(!textPosition("Latest marker", FONT_MEDIUM_LOCAL));
    assert(textPosition("Reply", FONT_MEDIUM_LOCAL) == reply);
#endif
    incoming("New arrival");
    draw(Page::Chat);
    assert(snapshot.unread && !snapshot.follow && snapshot.scroll == 0);
#ifndef CONTROLLER_ONLY
    assert(snapshot.messages.back().unread == UnreadState::Unread);
    assert(textPosition("New message below", FONT_SMALL_LOCAL));
    assertFooterHasNoInstructions();
    assert(pixelAt(49, 207) == peachInk);
    assert(textPosition("Reply", FONT_MEDIUM_LOCAL) == reply);
    writePreview("history.ppm");
#endif
    fakeScreen.overlayShowing = true;
    draw(Page::Chat);
    fakeScreen.overlayShowing = false;
    draw(Page::Chat);
    assert(snapshot.unread && !snapshot.follow && snapshot.scroll == 0);
    select();
    draw(Page::Reply);
    assert(snapshot.selected == 0);
    input(INPUT_BROKER_BACK);
    draw(Page::Chat);
    assert(snapshot.unread && snapshot.scroll == 0);
    next(20);
    draw(Page::Chat);
    assert(snapshot.follow && !snapshot.unread && snapshot.scroll == snapshot.maxScroll);
#ifndef CONTROLLER_ONLY
    const auto latest = textPosition("New arrival", FONT_MEDIUM_LOCAL);
    assert(latest && pixelAt(8, latest->y) == accentInk);
    assert(snapshot.messages.back().unread == UnreadState::Presented);
    assert(!textPosition("New message below", FONT_SMALL_LOCAL));
    assert(footerPixels(12, 32) == scrollingCue && footerIsBlank(32, 230));
#endif
    incoming("Queued after a new message");
    previous(2);
    draw(Page::Chat);
    draw(Page::Chat);
    assert(!snapshot.follow && snapshot.scroll == snapshot.maxScroll - 52);
}

void checkTypingAndReconfiguration()
{
    select();
    next();
    select();
    draw(Page::Compose);
    type("Typing testZ");
    input(INPUT_BROKER_BACK);
    select();
    draw(Page::Confirm);
    assert(snapshot.draft == "Typing test" && snapshot.selected == 1);
    next();
    fakeCanned.failSend = true;
    select();
    draw(Page::Confirm);
    assert(snapshot.failed && fakeCanned.sent.size() == 1);
#ifndef CONTROLLER_ONLY
    const auto sendError = textPosition("Could not send", FONT_SMALL_LOCAL, ink);
    assert(sendError && sendError->x >= 95 && sendError->x < 110 && sendError->y > 186);
#endif
    fakeCanned.failSend = false;
    select();
    draw(Page::Chat);
    assert(snapshot.messages.back().text == "Typing test" && snapshot.messages.back().delivery == Delivery::Pending);
    nowMs += 60001;
    draw(Page::Chat);
    assert(snapshot.messages.back().delivery == Delivery::Unconfirmed);
    ui::onDelivery(92, true);
    draw(Page::Chat);
    assert(snapshot.messages.back().delivery == Delivery::Relayed);

    type("Switch channel during review");
    draw(Page::Compose);
    select();
    draw(Page::Confirm);
    next();
    draw(Page::Confirm);
    assert(snapshot.selected == 1);
    channels.slots[2].settings.psk.bytes[0]++;
    select();
    draw(Page::Chat);
    assert(snapshot.messages.empty() && snapshot.draft.empty() && fakeCanned.sent.size() == 2);
    channels.slots[2].settings.psk.size = 1;
    draw(Page::Setup);
    enableFamily();
}

void checkLongUnbrokenText()
{
    channels.slots[2].settings.psk.bytes[0]++;
    draw(Page::Chat);
    const std::string longWord = "Start marker\n" + std::string(200, 'W') + "\nEnd marker";
    incoming(longWord);
    draw(Page::Chat);
    draw(Page::Chat);
    assert(snapshot.messages.front().text == longWord);
    assert(snapshot.messages.front().heightPx > 140 && snapshot.maxScroll > 25);
#ifndef CONTROLLER_ONLY
    assert(textPosition("End marker", FONT_MEDIUM_LOCAL));
    assert(!textPosition("Start marker", FONT_MEDIUM_LOCAL));
#endif
    previous(20);
    draw(Page::Chat);
    assert(!snapshot.follow && snapshot.scroll == 0);
#ifndef CONTROLLER_ONLY
    assert(textPosition("Start marker", FONT_MEDIUM_LOCAL));
    assert(!textPosition("End marker", FONT_MEDIUM_LOCAL));
#endif
    next(20);
    draw(Page::Chat);
    assert(snapshot.follow && snapshot.scroll == snapshot.maxScroll);
}

void checkNotifications()
{
    select();
    next(2);
    draw(Page::Reply);
    assert(snapshot.selected == 2);
#ifndef CONTROLLER_ONLY
    assert(textPosition("Notifications", FONT_MEDIUM_LOCAL));
#endif
    select();
    draw(Page::Notifications);
    assert(snapshot.selected == 1 && snapshot.alertMode == 1);
#ifndef CONTROLLER_ONLY
    assert(textPosition("Off", FONT_MEDIUM_LOCAL));
    const auto vibrate = textPosition("Vibrate", FONT_MEDIUM_LOCAL);
    assert(vibrate);
    assert(textPosition("Sound", FONT_MEDIUM_LOCAL));
    const auto current = textPosition("Current", FONT_SMALL_LOCAL);
    assert(current && std::abs(current->y - vibrate->y) < 7);
    assert(pixelAt(240, 85) == focusInk && pixelAt(240, 78) == rule);
    assert(pixelAt(12, 85) == accentInk && pixelAt(240, 55) == paper);
    writePreview("notifications.ppm");
#endif
    previous();
    select();
    draw(Page::Reply);
    assert(savedMode == alerts::Mode::Off && saveAttempts == 1);
    select();
    draw(Page::Notifications);
    assert(snapshot.selected == 0 && snapshot.alertMode == 0);
    next(2);
    failSettings = true;
    select();
    draw(Page::Notifications);
    assert(snapshot.settingsFailed && savedMode == alerts::Mode::Off && snapshot.alertMode == 0 && saveAttempts == 2);
#ifndef CONTROLLER_ONLY
    const auto settingsError = textPosition("Could not save", FONT_SMALL_LOCAL);
    assert(settingsError && settingsError->x >= 90 && settingsError->y > 186);
#endif
    failSettings = false;
    select();
    draw(Page::Reply);
    assert(savedMode == alerts::Mode::Sound && saveAttempts == 3);
    select();
    draw(Page::Notifications);
    assert(snapshot.selected == 2 && snapshot.alertMode == 2);
    previous();
    input(INPUT_BROKER_CANCEL);
    draw(Page::Reply);
    assert(savedMode == alerts::Mode::Sound && saveAttempts == 3);
}

void freshChat()
{
    ++channels.slots[2].settings.psk.bytes[0];
    draw(Page::Chat);
    assert(snapshot.messages.empty());
}

void checkControlCues()
{
    freshChat();
#ifndef CONTROLLER_ONLY
    const auto empty = footerPixels(12, 230);
#endif
    select();
    draw(Page::Reply);
#ifndef CONTROLLER_ONLY
    assertFooterHasNoInstructions();
    const auto menu = footerPixels(12, 230);
    const auto menuControls = footerPixels(12, 88);
    assert(menu != empty);
    const auto turn = footerPixels(12, 32);
    assert(std::count(turn.begin(), turn.end(), secondaryInk) > 12);
    assert(footerIsBlank(32, 44));
    assert(pixelAt(44, 204) == secondaryInk && pixelAt(71, 206) == secondaryInk);
    assert(pixelAt(443, 57) == accentInk && pixelAt(12, 61) == accentInk);
    assert(pixelAt(240, 61) == focusInk && pixelAt(240, 85) == paper);
#endif
    select();
    draw(Page::Quick);
#ifndef CONTROLLER_ONLY
    assertFooterHasNoInstructions();
    assert(footerPixels(12, 230) == menu);
#endif
    const auto *presets = fakeCanned.presets;
    fakeCanned.presets = "Only reply";
    draw(Page::Quick);
    assert(snapshot.presets.size() == 1);
#ifndef CONTROLLER_ONLY
    const auto backOnly = footerPixels(12, 230);
    const auto backOnlyControls = footerPixels(12, 61);
    assert(backOnly != menu && backOnly != empty);
    assert(pixelAt(12, 204) == secondaryInk && pixelAt(39, 206) == secondaryInk);
#endif
    fakeCanned.presets = presets;

    ui::resetToHome();
    select();
    next();
    select();
    draw(Page::Compose);
#ifndef CONTROLLER_ONLY
    assertFooterHasNoInstructions();
    assert(footerPixels(12, 61) == backOnlyControls);
    assert(textPosition("Hold Space for emoji", FONT_SMALL_LOCAL));
    const auto disabledReview = footerPixels(350, 465);
    assert(!textPosition("Review", FONT_MEDIUM_LOCAL));
#endif
    const auto sent = fakeCanned.sent.size();
    select();
    draw(Page::Compose);
    assert(snapshot.draft.empty() && fakeCanned.sent.size() == sent);
    type("A reply for Family");
    draw(Page::Compose);
#ifndef CONTROLLER_ONLY
    assertFooterHasNoInstructions();
    assert(footerPixels(12, 61) != backOnlyControls);
    assert(pixelAt(12, 204) == secondaryInk && pixelAt(39, 206) == barInk);
    assert(footerPixels(350, 465) != disabledReview);
    const auto review = textPosition("Review", FONT_MEDIUM_LOCAL);
    assert(review && review->x > 345 && review->y > 186);
#endif
    select();
    draw(Page::Confirm);
    assert(snapshot.selected == 1 && fakeCanned.sent.size() == sent);
#ifndef CONTROLLER_ONLY
    assertFooterHasNoInstructions();
    assert(footerPixels(12, 32) == turn);
    assert(footerIsBlank(32, 44));
    assert(footerPixels(12, 88) == menuControls);
    assert(textPosition("Location off", FONT_SMALL_LOCAL));
#endif
    next();
    draw(Page::Confirm);
    assert(snapshot.selected == 1);
    input(INPUT_BROKER_CANCEL);
    draw(Page::Compose);
    assert(fakeCanned.sent.size() == sent);

    ui::resetToHome();
    select();
    next(2);
    select();
    draw(Page::Notifications);
#ifndef CONTROLLER_ONLY
    assertFooterHasNoInstructions();
    assert(footerPixels(12, 230) == menu);
#endif
}

void checkStockOverlay()
{
#ifndef CONTROLLER_ONLY
    freshChat();
    type("Meet at the gate");
    draw(Page::Compose);
    fakeScreen.overlayShowing = true;
    draw(Page::Compose);
    assert(!display.usesFamilyFrame);
    assert(std::all_of(display.pixels.begin(), display.pixels.end(), [](uint16_t pixel) { return pixel == 0 || pixel == 0xffff; }));
    assert(pixelAt(4, 5) == 0 && pixelAt(240, 60) == 0);
    assert(textPosition("Meet at the gate", FONT_MEDIUM_LOCAL, 0xffff));
    const auto review = textPosition("Review", FONT_MEDIUM_LOCAL, 0);
    assert(review && review->y > 186 && pixelAt(356, 190) == 0xffff);
    writePreview("stock-overlay.ppm");
    fakeScreen.overlayShowing = false;
    draw(Page::Compose);
    ui::resetToHome();
#endif
}

void checkBattery()
{
    ui::resetToHome();
    draw(Page::Chat);
    assert(snapshot.batteryPercent == 78 && !snapshot.charging);
#ifndef CONTROLLER_ONLY
    const auto status = textPosition("78%", FONT_SMALL_LOCAL);
    assert(status && status->x > 360 && status->y < 36);
    assert(pixelAt(442, 22) == secondaryInk && pixelAt(462, 22) == barInk);
    const auto batteryRegion = []() {
        std::vector<uint16_t> pixels;
        for (int y = 0; y < 44; ++y)
            for (int x = 360; x < display.getWidth(); ++x)
                pixels.push_back(pixelAt(x, y));
        return pixels;
    };
    const auto normal = batteryRegion();
#endif
    fakePower.charging = true;
    draw(Page::Chat);
    assert(snapshot.batteryPercent == 78 && snapshot.charging);
#ifndef CONTROLLER_ONLY
    const auto charging = batteryRegion();
    assert(charging != normal);
    assert(textPosition("Charging 78%", FONT_SMALL_LOCAL));
    assert(pixelAt(442, 22) == ink);
#endif
    fakePower.charging = false;
    fakePower.batteryPercent = 12;
    draw(Page::Chat);
    assert(snapshot.batteryPercent == 12 && !snapshot.charging);
#ifndef CONTROLLER_ONLY
    assert(textPosition("12%", FONT_SMALL_LOCAL));
    assert(pixelAt(441, 22) == ink && pixelAt(446, 22) == barInk);
#endif
    fakePower.hasBattery = false;
    draw(Page::Chat);
    assert(snapshot.batteryPercent == -1);
#ifndef CONTROLLER_ONLY
    const auto noBattery = batteryRegion();
    assert(noBattery != normal && noBattery != charging);
    assert(!textPosition("78%", FONT_SMALL_LOCAL));
#endif
    fakePower.hasBattery = true;
    fakePower.batteryPercent = 101;
    draw(Page::Chat);
    assert(snapshot.batteryPercent == -1);
#ifndef CONTROLLER_ONLY
    assert(batteryRegion() == noBattery);
#endif
    powerStatus = nullptr;
    draw(Page::Chat);
    assert(snapshot.batteryPercent == -1 && !snapshot.charging);
#ifndef CONTROLLER_ONLY
    assert(batteryRegion() == noBattery);
#endif
    fakePower = {};
    powerStatus = &fakePower;
    select();
    draw(Page::Reply);
    assert(snapshot.batteryPercent == 78);
#ifndef CONTROLLER_ONLY
    assert(batteryRegion() == normal);
#endif
    input(INPUT_BROKER_BACK);
    draw(Page::Chat);
}

void checkWakeAndEviction()
{
    freshChat();
    for (int n = 0; n < 40; ++n)
        incoming("Entry " + std::to_string(n));
    draw(Page::Chat);
    draw(Page::Chat);
    assert(snapshot.messages.size() == 40 && snapshot.follow);
    previous(18);
    draw(Page::Chat);
    const int oldScroll = snapshot.scroll;
    const int removedHeight = snapshot.messages[0].heightPx + snapshot.messages[1].heightPx;
    incoming("Entry 40");
    incoming("Entry 41");
    draw(Page::Chat);
    assert(snapshot.messages.size() == 40);
    assert(snapshot.messages.front().text == "Entry 2" && snapshot.messages.back().text == "Entry 41");
    assert(snapshot.scroll == oldScroll - removedHeight && snapshot.unread && !snapshot.follow);

    select();
    next(2);
    select();
    draw(Page::Notifications);
    assert(snapshot.selected == static_cast<int>(savedMode));
    const int saves = saveAttempts;
    previous();
    draw(Page::Notifications);
    assert(snapshot.selected != static_cast<int>(savedMode));
    ui::resetToHome();
    draw(Page::Chat);
    assert(snapshot.messages.size() == 40 && snapshot.follow && !snapshot.unread);
    assert(savedMode == alerts::Mode::Sound && saveAttempts == saves);
    select();
    next(2);
    select();
    draw(Page::Notifications);
    assert(snapshot.selected == static_cast<int>(savedMode));
    ui::resetToHome();
    draw(Page::Chat);

    incoming("Entry 42");
    previous(500);
    draw(Page::Chat);
    draw(Page::Chat);
    assert(snapshot.messages.front().text == "Entry 3" && snapshot.messages.back().text == "Entry 42");
    assert(!snapshot.follow && snapshot.scroll == snapshot.maxScroll - 16 * 26);
}

void sendFromChat(const std::string &text)
{
    type(text);
    select();
    draw(Page::Confirm);
    next();
    draw(Page::Confirm);
    select();
    draw(Page::Chat);
}

void checkMultipleRelays()
{
    freshChat();
    const uint32_t firstId = 91 + fakeCanned.sent.size();
    sendFromChat("First send");
    sendFromChat("Second send");
    assert(snapshot.messages.size() == 2);
    assert(snapshot.messages[0].delivery == Delivery::Pending && snapshot.messages[1].delivery == Delivery::Pending);
    ui::onDelivery(firstId, false);
    draw(Page::Chat);
    assert(snapshot.messages[0].delivery == Delivery::Unconfirmed && snapshot.messages[1].delivery == Delivery::Pending);
    ui::onDelivery(firstId + 1, true);
    draw(Page::Chat);
    assert(snapshot.messages[0].delivery == Delivery::Unconfirmed && snapshot.messages[1].delivery == Delivery::Relayed);
    ui::onDelivery(firstId, true);
    draw(Page::Chat);
    assert(snapshot.messages[0].delivery == Delivery::Relayed && snapshot.messages[1].delivery == Delivery::Relayed);
    ui::onDelivery(firstId, false);
    draw(Page::Chat);
    assert(snapshot.messages[0].delivery == Delivery::Relayed);
}

void checkReviewCannotBeSkipped()
{
    freshChat();
    const auto sends = fakeCanned.sent.size();
    type("Never send unseen");
    const auto enterOpening = PagerSelectPress::issue();
    input(INPUT_BROKER_SELECT, 0, enterOpening);
    const auto wheelBeforePaint = PagerSelectPress::issue();
    input(INPUT_BROKER_SELECT, 0, wheelBeforePaint);
    draw(false);
    assert(snapshot.page == Page::Confirm && snapshot.selected == 1 && fakeCanned.sent.size() == sends);
    const auto beforeTransfer = PagerSelectPress::issue();
    input(INPUT_BROKER_SELECT, 0, beforeTransfer);
    uint32_t enterDrainedAtTransfer = 0;
    static uint32_t *captured = nullptr;
    captured = &enterDrainedAtTransfer;
    ui::onFramePresented([] {
        *captured = PagerSelectPress::issue();
        return true;
    });
    captured = nullptr;
    for (const auto press : {enterOpening, wheelBeforePaint, beforeTransfer, enterDrainedAtTransfer, uint32_t{0}})
        input(INPUT_BROKER_SELECT, 0, press);
    assert(fakeCanned.sent.size() == sends);

    fakeScreen.overlayShowing = true;
    draw(Page::Confirm);
    const auto pressDuringOverlay = PagerSelectPress::issue();
    select();
    fakeScreen.overlayShowing = false;
    input(INPUT_BROKER_SELECT, 0, pressDuringOverlay);
    draw(false);
    ui::onFramePresented([] { return false; });
    select();
    draw(Page::Confirm);
    input(INPUT_BROKER_SELECT, 0, pressDuringOverlay);
    assert(fakeCanned.sent.size() == sends);

    previous();
    select();
    draw(Page::Confirm);
    assert(snapshot.selected == 0 && fakeCanned.sent.size() == sends);
    next();
    const auto beforeSelectionPaint = PagerSelectPress::issue();
    input(INPUT_BROKER_SELECT, 0, beforeSelectionPaint);
    draw(Page::Confirm);
    assert(snapshot.selected == 1);
    input(INPUT_BROKER_SELECT, 0, beforeSelectionPaint);
    assert(!ui::handleInputEvent({"UserButton", INPUT_BROKER_SELECT, 0, 0, 0}));
    input(INPUT_BROKER_BACK);
    draw(Page::Compose);
    assert(fakeCanned.sent.size() == sends && snapshot.draft == "Never send unseen");

    select();
    draw(Page::Confirm);
    previous();
    draw(Page::Confirm);
    select();
    draw(Page::Compose);
    const auto wheelOpening = PagerSelectPress::issue();
    input(INPUT_BROKER_SELECT, 0, wheelOpening);
    draw(Page::Confirm);
    assert(snapshot.selected == 1);
    input(INPUT_BROKER_SELECT, 0, wheelOpening);
    fakeCanned.failSend = true;
    const auto failedAttempt = PagerSelectPress::issue();
    input(INPUT_BROKER_SELECT, 0, failedAttempt);
    draw(Page::Confirm);
    assert(snapshot.failed && fakeCanned.sent.size() == sends);
    fakeCanned.failSend = false;
    input(INPUT_BROKER_SELECT, 0, failedAttempt);
    assert(fakeCanned.sent.size() == sends);
    const auto secondPress = PagerSelectPress::issue();
    input(INPUT_BROKER_SELECT, 0, secondPress);
    draw(Page::Chat);
    input(INPUT_BROKER_SELECT, 0, secondPress);
    assert(fakeCanned.sent.size() == sends + 1 && fakeCanned.sent.back() == "Never send unseen");
}

void checkEdgePayloads()
{
    freshChat();
    const std::string text = "Left edge\tIt\u2019s safe\n"
                             "caf\u00e9\n"
                             "Thumb \U0001F44D\n"
                             "Unknown \U0001FA75\n"
                             "Truncated \xf0\x9f";
    incoming(text);
    draw(Page::Chat);
    assert(snapshot.messages.size() == 1);
    auto storedText = text;
    storedText[9] = ' ';
    assert(snapshot.messages.front().text == storedText);
#ifndef CONTROLLER_ONLY
    assert(textPosition("Left edge It's safe", FONT_MEDIUM_LOCAL));
    assert(textPosition("caf\xe9", FONT_MEDIUM_LOCAL));
    assert(textPosition("Unknown ?", FONT_MEDIUM_LOCAL));
    const auto thumbLabel = textPosition("Thumb", FONT_MEDIUM_LOCAL, ink);
    assert(thumbLabel);
    std::set<uint16_t> thumbColors;
    for (int y = thumbLabel->y - 4; y < thumbLabel->y + 16; ++y) {
        for (int x = thumbLabel->x + 30; x < thumbLabel->x + 65; ++x) {
            const auto pixel = pixelAt(x, y);
            if (pixel != paper && pixel != ink && pixel != rule)
                thumbColors.insert(pixel);
        }
    }
    assert(thumbColors.size() >= 4);
    writePreview("emoji.ppm");
    fakeScreen.overlayShowing = true;
    draw(Page::Chat);
    const auto *thumb = graphics::EmoteRenderer::findEmoteByLabel("\U0001F44D");
    assert(thumb);
    const auto position = emotePosition(*thumb, std::min<int>(thumb->height, FONT_MEDIUM_LOCAL[1] - 2));
    assert(position && position->x > thumbLabel->x + 30 && position->x < thumbLabel->x + 65);
    fakeScreen.overlayShowing = false;
#endif
    // The live Family transcript renders the complete incoming packet, including
    // a glyph that crosses the separate stock history store's 219-byte limit.
    for (const std::string &glyph : {std::string("é"), std::string("⌂"), std::string("👍")}) {
        for (size_t bytes = 1; bytes < glyph.size(); ++bytes) {
            const std::string wire = std::string(219 - bytes, 'x') + glyph + "tail";
            incoming(wire);
            ui::drawFrame(&display, nullptr, 0, 0);
            assert(snapshot.messages.back().text == wire && snapshot.messages.back().heightPx > 0);
        }
    }
    const std::string start = "Begin ";
    const std::string end = " EndMarker";
    type(start + std::string(MAX_TEXT_LENGTH - start.size() - end.size(), 'W') + end + "too long");
    draw(Page::Compose);
    assert(snapshot.draft.size() == MAX_TEXT_LENGTH && snapshot.draft.substr(snapshot.draft.size() - end.size()) == end);
    select();
    draw(Page::Confirm);
    assert(snapshot.selected == 1);
#ifndef CONTROLLER_ONLY
    writePreview("review.ppm");
    assert(textPosition("Begin", FONT_SMALL_LOCAL));
    assert(textPosition("EndMarker", FONT_SMALL_LOCAL));
#endif
}

void checkQuickReplyFiltering()
{
    freshChat();
    const char *previousPresets = fakeCanned.presets;
    const std::string controlOnly(30, '\x01');
    const std::string malformed = "\xf0\x9f";
    const std::string nonAsciiWhitespace = u8"\u00a0";
    const std::string rawText = "\x01 \tKeep the raw bytes\r\x7f";
    const std::string atLimit(MAX_TEXT_LENGTH, 'X');
    const std::string tooLong(MAX_TEXT_LENGTH + 1, 'Y');
    std::string settings = "||| \t\r\n|\x7f|" + controlOnly + '|' + malformed + '|' + nonAsciiWhitespace + '|' + rawText +
                           '|' + atLimit + '|' + tooLong + '|';
    fakeCanned.presets = settings.c_str();
    select();
    draw(Page::Reply);
    select();
    draw(Page::Quick);
    const std::vector<std::string> expected{malformed, nonAsciiWhitespace, rawText, atLimit};
    assert(snapshot.presets == expected);

    std::fill(settings.begin(), settings.end(), '\x7f');
    const std::string_view changed = "Replaced reply|\t\x7f||";
    std::copy(changed.begin(), changed.end(), settings.begin());
    draw(Page::Quick);
    assert(snapshot.presets == std::vector<std::string>{"Replaced reply"});
    fakeCanned.presets = previousPresets;
}

void checkLocationControls()
{
    freshChat();
    select();
    next(4);
    draw(Page::Reply);
    assert(snapshot.selected == static_cast<int>(ReplyOption::ShareLocation));
#ifndef CONTROLLER_ONLY
    assert(textPosition("Find Family", FONT_MEDIUM_LOCAL));
    assert(textPosition("Share location on send", FONT_MEDIUM_LOCAL));
#endif
    select();
    draw(Page::ShareLocation);
    assert(snapshot.selected == 0 && !snapshot.sharing && !sharing && findingChanges.empty());
#ifndef CONTROLLER_ONLY
    assert(textPosition("Off", FONT_MEDIUM_LOCAL));
    assert(textPosition("On", FONT_MEDIUM_LOCAL));
    writePreview("share-location.ppm");
#endif
    next();
    failShareSave = true;
    select();
    draw(Page::ShareLocation);
    assert(snapshot.settingsFailed && !snapshot.sharing);
    failShareSave = false;
    select();
    draw(Page::Reply);
    assert(sharing && findingChanges == std::vector<bool>{true});
#ifndef CONTROLLER_ONLY
    const auto earlyFix = textPosition("GPS fix 4s old", FONT_SMALL_LOCAL, secondaryInk);
    const auto battery = textPosition("78%", FONT_SMALL_LOCAL, secondaryInk);
    assert(earlyFix && battery && earlyFix->x > 240 && earlyFix->x + 60 < battery->x && earlyFix->y < 38);
#endif
    select();
    draw(Page::ShareLocation);
    assert(snapshot.selected == 1 && snapshot.sharing);
    input(INPUT_BROKER_CANCEL);
    input(INPUT_BROKER_BACK);
    draw(Page::Chat);
    assert((findingChanges == std::vector<bool>{true, false}));

    type("Waiting by the gate");
    draw(Page::Compose);
    assert((findingChanges == std::vector<bool>{true, false, true}));
    input(INPUT_BROKER_ANYKEY, INPUT_BROKER_MSG_EMOTE_LIST);
    draw(Page::Emoji);
    input(INPUT_BROKER_BACK);
    draw(Page::Compose);
    assert(snapshot.draft == "Waiting by the gate" && snapshot.location == LocationStatus::Ready);
    assert((findingChanges == std::vector<bool>{true, false, true}));
    ui::setScreenAwake(false);
    ui::setScreenAwake(true);
    assert((findingChanges == std::vector<bool>{true, false, true, false, true}));
    select();
    draw(Page::Confirm);
    assert(snapshot.location == LocationStatus::Ready && snapshot.gpsFixAgeMs == 4062 && findingChanges.size() == 5);
#ifndef CONTROLLER_ONLY
    const auto status = textPosition("GPS fix 4s old", FONT_SMALL_LOCAL);
    assert(status && status->x < 235 && status->y > 186);
#endif
    next();
    fakeCanned.failSend = true;
    select();
    draw(Page::Confirm);
    assert(snapshot.failed && attachments == 0);
    fakeCanned.failSend = false;
    select();
    draw(Page::Chat);
    assert(attachments == 1 && snapshot.messages.back().packetId == attachedToText);
    assert(snapshot.messages.back().location == LocationStatus::Queued);
    assert(radioQueries == std::vector<uint32_t>{attachedToText} && !findingChanges.back());
#ifndef CONTROLLER_ONLY
    assert(textPosition("Location queued for radio", FONT_SMALL_LOCAL));
#endif
    ui::onDelivery(attachedToText, true);
    draw(Page::Chat);
    assert(snapshot.messages.back().delivery == Delivery::Relayed && snapshot.messages.back().location == LocationStatus::Queued);
    radioStatuses.at(attachedToText) = location::ShareStatus::Transmitted;
    draw(Page::Chat);
    assert(snapshot.messages.back().location == LocationStatus::Transmitted);
#ifndef CONTROLLER_ONLY
    assert(textPosition("Text relayed on mesh", FONT_SMALL_LOCAL));
    assert(textPosition("Location sent over radio", FONT_SMALL_LOCAL));
#endif
    const auto queriesAfterTransmit = radioQueries.size();
    draw(Page::Chat);
    assert(radioQueries.size() == queriesAfterTransmit);

    select();
    select();
    draw(Page::Quick);
    assert(findingChanges.back());
    select();
    draw(Page::Confirm);
    assert(snapshot.selected == 1);
    previewStatus = location::ShareStatus::NoFix;
    draw(Page::Confirm);
    assert(snapshot.location == LocationStatus::NoFix && snapshot.gpsFixAgeMs == UINT32_MAX);
#ifndef CONTROLLER_ONLY
    assert(textPosition("Looking for GPS", FONT_SMALL_LOCAL));
#endif
    previewStatus = location::ShareStatus::Stale;
    draw(Page::Confirm);
    assert(snapshot.location == LocationStatus::Stale);
    previewStatus = location::ShareStatus::Blocked;
    draw(Page::Confirm);
    assert(snapshot.location == LocationStatus::Blocked);
    previewStatus = location::ShareStatus::GpsDisabled;
    draw(Page::Confirm);
    assert(snapshot.location == LocationStatus::GpsDisabled);
#ifndef CONTROLLER_ONLY
    assert(textPosition("GPS disabled", FONT_SMALL_LOCAL));
#endif
    sentStatus = location::ShareStatus::NoFix;
    select();
    draw(Page::Chat);
    assert(attachments == 2 && snapshot.messages.back().location == LocationStatus::NoFix);
    assert(radioQueries.size() == queriesAfterTransmit && !findingChanges.back());

    sentStatus = location::ShareStatus::Queued;
    for (const auto outcome : {location::ShareStatus::TxFailed, location::ShareStatus::TxUnconfirmed}) {
        type("On the way");
        select();
        draw(Page::Confirm);
        next();
        select();
        draw(Page::Chat);
        assert(snapshot.messages.back().location == LocationStatus::Queued);
        radioStatuses.at(attachedToText) = outcome;
        draw(Page::Chat);
        const auto expected = outcome == location::ShareStatus::TxFailed ? LocationStatus::TxFailed : LocationStatus::TxUnconfirmed;
        assert(snapshot.messages.back().location == expected);
#ifndef CONTROLLER_ONLY
        const auto label = outcome == location::ShareStatus::TxFailed ? "Location radio send failed" : "Location radio send unconfirmed";
        assert(textPosition(label, FONT_SMALL_LOCAL));
#endif
    }

    select();
    next(4);
    select();
    previous();
    select();
    draw(Page::Reply);
    assert(!sharing);
    input(INPUT_BROKER_BACK);
    type("Text only");
    select();
    draw(Page::Confirm);
    assert(snapshot.location == LocationStatus::Off);
    next();
    select();
    draw(Page::Chat);
    assert(attachments == 4 && snapshot.messages.back().location == LocationStatus::Off && !findingChanges.back());
}

void checkFindFamily()
{
    findingChanges.clear();
    freshChat();
    select();
    next(3);
    select();
    draw(Page::FindFamily);
    assert(findingChanges == std::vector<bool>{true});
    assert(snapshot.locationTotal == 0 && snapshot.locations.empty() && !snapshot.ownFresh);
#ifndef CONTROLLER_ONLY
    assert(textPosition("No Family locations yet", FONT_MEDIUM_LOCAL));
    assert(textPosition("Share a location from another Family radio.", FONT_SMALL_LOCAL));
    assert(textPosition("Head to your agreed meetup spot.", FONT_SMALL_LOCAL, secondaryInk));
    assert(textPosition("No current GPS fix", FONT_SMALL_LOCAL));
    assert(textPosition("Find Family", FONT_LARGE_LOCAL, ink));
#endif
    receiveState = location::ReceiveStatus::TimeRequired;
    locationTimeReady = false;
    draw(Page::FindFamily);
    assert(!snapshot.locationTimeReady && snapshot.receiveStatus == location::ReceiveStatus::TimeRequired);
#ifndef CONTROLLER_ONLY
    const auto waiting = textPosition("Waiting for GPS time", FONT_SMALL_LOCAL);
    assert(waiting && waiting->x < 50 && waiting->y > 55 && waiting->y < 140);
    assert(textPosition("Enable GPS and move into open sky.", FONT_SMALL_LOCAL));
    assert(!textPosition("No current GPS fix", FONT_SMALL_LOCAL));
    assert(!textPosition("Share a location from another Family radio.", FONT_SMALL_LOCAL));
    writePreview("find-family-empty.ppm");
#endif
    locationTimeReady = true;
    draw(Page::FindFamily);
#ifndef CONTROLLER_ONLY
    assert(textPosition("Ready for a fresh fix", FONT_SMALL_LOCAL));
#endif
    constexpr struct {
        location::ReceiveStatus state;
        const char *status;
        const char *hint;
    } diagnosticCases[]{
        {location::ReceiveStatus::Blocked, "Family position blocked", "Use a unique Family key and turn off Family MQTT."},
        {location::ReceiveStatus::TimestampRejected, "Fix time rejected", "Send a fresh fix and check the sender's clock."},
        {location::ReceiveStatus::MissingFix, "Sender has no usable fix", "Check the sender's radio GPS or phone location."},
    };
    for (const auto &diagnostic : diagnosticCases) {
        receiveState = diagnostic.state;
        draw(Page::FindFamily);
        assert(snapshot.receiveStatus == diagnostic.state);
#ifndef CONTROLLER_ONLY
        const auto status = textPosition(diagnostic.status, FONT_SMALL_LOCAL);
        assert(status && status->x < 50 && status->y > 55 && status->y < 140);
        assert(textPosition(diagnostic.hint, FONT_SMALL_LOCAL));
        assert(!textPosition("No current GPS fix", FONT_SMALL_LOCAL));
#endif
    }
    const int queriesWhileEmpty = receiveQueries;

    const auto previousNodeCount = db.nodes.size();
    meshtastic_NodeInfoLite mia;
    mia.num = 2;
    std::strcpy(mia.user.long_name, "Mia");
    db.nodes.push_back(mia);
    meshtastic_NodeInfoLite jordan;
    jordan.num = 3;
    std::strcpy(jordan.user.long_name, "Jordan");
    db.nodes.push_back(jordan);
    const std::string fourthName = "A fourth family member";
    meshtastic_NodeInfoLite fourth;
    fourth.num = 4;
    std::strcpy(fourth.user.long_name, fourthName.c_str());
    db.nodes.push_back(fourth);
    fixes = {{1, 10, false, true, 460, "NE", 8}, {2, 615, true, true, 50, "S", 609},
             {3, 45, false, true, 952, "N", 34}, {4, 28, false, true, 1496, "W", 27}};
    draw(Page::FindFamily);
    assert(snapshot.locationTotal == 4 && locationWindowCapacity == 3 && snapshot.locations.size() == 3);
    assert(snapshot.locations[0].distance.empty() && snapshot.locations[0].bearing.empty());
    assert(receiveQueries == queriesWhileEmpty && snapshot.receiveStatus == location::ReceiveStatus::Waiting);

    ownFresh = true;
    draw(Page::FindFamily);
    assert(snapshot.ownFresh && snapshot.locations[0].distance == "460 m NE" && snapshot.locations[0].bearing == "NE");
    assert(snapshot.locations[1].distance == "50 m S" && snapshot.locations[1].age == "Stale | 10 min ago");
    fixes[2].ageSeconds = UINT32_MAX;
    fixes[2].stale = true;
    fixes[2].reportAgeSeconds = 600;
    draw(Page::FindFamily);
    assert(snapshot.locations[2].distance == "952 m N" && snapshot.locations[2].age == "Fix time unknown | At least 10 min old");
#ifndef CONTROLLER_ONLY
    const auto alex = textPosition("Alex", FONT_MEDIUM_LOCAL);
    const auto range = textPosition("460 m NE", FONT_LARGE_LOCAL);
    const auto staleRange = textPosition("50 m S", FONT_LARGE_LOCAL);
    const auto historicalRange = textPosition("952 m N", FONT_LARGE_LOCAL);
    const auto lastReport = textPosition("Last report", FONT_SMALL_LOCAL, peachInk);
    const auto recentReport = textPosition("Last report", FONT_SMALL_LOCAL, secondaryInk);
    const auto staleAge = textPosition("Stale | 10 min ago", FONT_SMALL_LOCAL);
    assert(!textPosition("Head to your agreed meetup spot.", FONT_SMALL_LOCAL, secondaryInk));
    assert(alex && range && alex->x < 50 && range->x > 300 && range->y >= 48 && range->y < 70);
    assert(staleRange && historicalRange && range->y < staleRange->y && staleRange->y < historicalRange->y);
    assert(lastReport && staleAge && recentReport && lastReport->x > 300 && staleAge->x < 50);
    assert(recentReport->y > range->y && recentReport->y < staleRange->y);
    assert(lastReport->y > staleRange->y && lastReport->y < historicalRange->y);
    assert(textPosition("Fix time unknown | At least 10 min old", FONT_SMALL_LOCAL));
    assert(!textPosition(fourthName, FONT_MEDIUM_LOCAL));
    assert(textPosition("Find Family", FONT_LARGE_LOCAL, ink));
    const auto north = textPosition("N", FONT_SMALL_LOCAL, secondaryInk);
    assert(north && north->x > 440 && north->y >= 48 && north->y < 63);
    assert(pixelAt(457, 67) == accentInk); // Northeast on the first row.
    assert(pixelAt(451, 123) == peachInk); // South on the stale row.
    assert(pixelAt(451, 155) == peachInk); // North on the untimed row.
    writePreview("find-family.ppm");
#endif
    fixes[2].reportAgeSeconds = 0;
    draw(Page::FindFamily);
    assert(snapshot.locations[2].distance == "952 m N" && snapshot.locations[2].age == "Fix time unknown | Heard just now");
    ownFresh = false;
    draw(Page::FindFamily);
    assert(std::all_of(snapshot.locations.begin(), snapshot.locations.end(), [](const auto &member) {
        return member.distance.empty() && member.bearing.empty();
    }));
#ifndef CONTROLLER_ONLY
    const auto noFix = textPosition("No current GPS fix", FONT_SMALL_LOCAL);
    assert(noFix && noFix->x > 300 && noFix->y >= 196);
    assert(!textPosition("Last report", FONT_SMALL_LOCAL));
    assert(!textPosition("460 m NE", FONT_LARGE_LOCAL));
    assert(pixelAt(457, 67) == paper);
    assert(textPosition("Fix time unknown | Heard just now", FONT_SMALL_LOCAL));
    writePreview("find-family-no-fix.ppm");
#endif
    ownFresh = true;
    fixes[0].distanceMeters = 219;
    fixes[0].direction = "";
    draw(Page::FindFamily);
    assert(snapshot.locations[0].distance == "219 m" && snapshot.locations[0].bearing.empty());
#ifndef CONTROLLER_ONLY
    assert(textPosition("219 m", FONT_LARGE_LOCAL));
    assert(pixelAt(451, 67) == paper);
#endif
    fixes[0].direction = "N";
    draw(Page::FindFamily);
    assert(snapshot.locations[0].distance == "219 m N");
    next();
    draw(Page::FindFamily);
    assert(snapshot.selected == 1 && snapshot.locationTotal == 4 && snapshot.locations.size() == 3);
    assert(snapshot.locations.front().name == "Mia" && snapshot.locations.back().name == fourthName);
#ifndef CONTROLLER_ONLY
    assert(textPosition(fourthName, FONT_MEDIUM_LOCAL));
    assert(!textPosition("Alex", FONT_MEDIUM_LOCAL));
    const auto fourthRange = textPosition("1.4 km W", FONT_LARGE_LOCAL, ink);
    const std::string longName(27, 'W');
    std::strcpy(db.nodes.back().user.long_name, longName.c_str());
    draw(Page::FindFamily);
    const auto clippedNameStart = textPosition("WWWW", FONT_MEDIUM_LOCAL, ink);
    assert(fourthRange && clippedNameStart && clippedNameStart->x < 40 && std::abs(clippedNameStart->y - fourthRange->y) < 12);
    assert(textPosition("1.4 km W", FONT_LARGE_LOCAL, ink) == fourthRange);
    assert(!textPosition(longName, FONT_MEDIUM_LOCAL));
#endif
    const auto fourthFix = fixes.back();
    fixes.pop_back();
    draw(Page::FindFamily);
    assert(snapshot.selected == 0 && snapshot.locationTotal == 3 && snapshot.locations.front().name == "Alex");
    next();
    draw(Page::FindFamily);
    assert(snapshot.selected == 0 && snapshot.locations.back().name == "Jordan");
    fixes.push_back(fourthFix);
    ui::setScreenAwake(false);
    ui::setScreenAwake(true);
    input(INPUT_BROKER_BACK);
    draw(Page::Reply);
    assert((findingChanges == std::vector<bool>{true, false, true, false}));
    select();
    draw(Page::FindFamily);
    ++channels.slots[2].settings.psk.bytes[0];
    draw(Page::Chat);
    assert(snapshot.locationTotal == 0 && snapshot.locations.empty());
    assert((findingChanges == std::vector<bool>{true, false, true, false, true, false}));
    fixes.clear();
    db.nodes.resize(previousNodeCount);
    ownFresh = false;
    receiveState = location::ReceiveStatus::Waiting;
}

void checkHome()
{
    freshChat();
    sharing = false;
    findingChanges.clear();
    const auto sentBefore = fakeCanned.sent.size();
    const auto attachmentsBefore = attachments;
    const auto radioQueriesBefore = radioQueries.size();
    assert(!snapshot.home.saved && homeSaveCalls == 0 && homeClearCalls == 0);

    select();
    next(static_cast<int>(ReplyOption::Settings));
    draw(Page::Reply);
    assert(snapshot.selected == static_cast<int>(ReplyOption::Settings));
    select();
    draw(Page::Settings);
    assert(findingChanges.empty());
#ifndef CONTROLLER_ONLY
    assert(textPosition("Settings", FONT_LARGE_LOCAL));
    assert(textPosition("Home", FONT_MEDIUM_LOCAL));
#endif
    select();
    draw(Page::Home);
    assert(!snapshot.home.saved && snapshot.selected == 0 && findingChanges == std::vector<bool>{true});
#ifndef CONTROLLER_ONLY
    assert(textPosition("Save current location", FONT_MEDIUM_LOCAL));
    writePreview("home-unset.ppm");
#endif
    select();
    draw(Page::Home);
    assert(snapshot.homeIssue == HomeIssue::NoFix && homeSaveCalls == 0);
    localHomeFix = home::Fix::Stale;
    select();
    draw(Page::Home);
    assert(snapshot.homeIssue == HomeIssue::Stale && homeSaveCalls == 0);
    localHomeFix = home::Fix::Disabled;
    select();
    draw(Page::Home);
    assert(snapshot.homeIssue == HomeIssue::GpsDisabled && homeSaveCalls == 0);

    localHomeFix = home::Fix::Ready;
    const auto opened = PagerSelectPress::issue();
    input(INPUT_BROKER_SELECT, 0, opened);
    draw(Page::HomeConfirm);
    assert(snapshot.homeAction == HomeAction::Save && snapshot.selected == 0);
    input(INPUT_BROKER_SELECT, 0, opened);
    draw(Page::HomeConfirm);
    next();
    const auto beforePaint = PagerSelectPress::issue();
    draw(Page::HomeConfirm);
    assert(snapshot.selected == 1);
    input(INPUT_BROKER_SELECT, 0, beforePaint);
    input(INPUT_BROKER_SELECT);
    draw(Page::HomeConfirm);
    assert(homeSaveCalls == 0);
    input(INPUT_BROKER_BACK);
    draw(Page::Home);
    assert(!snapshot.home.saved && homeSaveCalls == 0);

    const auto reviewHomeAction = [] {
        select();
        draw(Page::HomeConfirm);
        assert(snapshot.selected == 0);
        next();
        draw(Page::HomeConfirm);
        assert(snapshot.selected == 1);
    };
    reviewHomeAction();
    localHomeFix = home::Fix::Stale;
    select();
    draw(Page::Home);
    assert(!snapshot.home.saved && snapshot.homeIssue == HomeIssue::Stale && homeSaveCalls == 1);

    localHomeFix = home::Fix::Ready;
    homeSaveFails = true;
    reviewHomeAction();
    select();
    draw(Page::Home);
    assert(!snapshot.home.saved && snapshot.homeIssue == HomeIssue::SaveFailed && homeSaveCalls == 2);

    homeSaveFails = false;
    reviewHomeAction();
    const auto savedBy = PagerSelectPress::issue();
    input(INPUT_BROKER_SELECT, 0, savedBy);
    draw(Page::Home);
    assert(snapshot.home.saved && snapshot.home.nearby && savedHomeRevision == 3 && homeSaveCalls == 3);
    input(INPUT_BROKER_SELECT, 0, savedBy);
    draw(Page::HomeConfirm);
    assert(snapshot.homeAction == HomeAction::Replace && snapshot.selected == 0 && homeSaveCalls == 3);
    input(INPUT_BROKER_CANCEL);
    draw(Page::Home);

    homeRangeMeters = 320;
    draw(Page::Home);
    assert(snapshot.homeDistance == "320 m NW" && !snapshot.home.nearby);
#ifndef CONTROLLER_ONLY
    assert(textPosition("Replace with current location", FONT_MEDIUM_LOCAL));
#endif
    localHomeFix = home::Fix::NoFix;
    draw(Page::Home);
    assert(snapshot.home.saved && !snapshot.home.hasDistance && snapshot.homeDistance.empty());

    localHomeFix = home::Fix::Ready;
    reviewHomeAction();
    assert(snapshot.homeAction == HomeAction::Replace);
    select();
    draw(Page::Home);
    assert(snapshot.home.saved && snapshot.home.nearby && savedHomeRevision == 4 && homeSaveCalls == 4);

    input(INPUT_BROKER_BACK);
    draw(Page::Settings);
    assert((findingChanges == std::vector<bool>{true, false}));
    input(INPUT_BROKER_BACK);
    draw(Page::Reply);
    previous(static_cast<int>(ReplyOption::Settings) - static_cast<int>(ReplyOption::FindFamily));
    select();
    meshtastic_NodeInfoLite mia;
    mia.num = 14;
    std::strcpy(mia.user.long_name, "Mia");
    db.nodes.push_back(mia);
    fixes = {{1, 18, false, true, 85, "NE"}, {14, 42, false, true, 250, "S"},
             {15, 62, false, false, 0, ""}, {16, 193, false, false, 0, ""}};
    homeRangeMeters = 320;
    ownFresh = true;
    draw(Page::FindFamily);
    assert(snapshot.home.saved && snapshot.home.hasDistance);
    assert(snapshot.locationTotal == 4 && locationWindowCapacity == 2 && snapshot.locations.size() == 2);
    assert(snapshot.locations.front().name == "Alex" && snapshot.locations.back().name == "Mia");
#ifndef CONTROLLER_ONLY
    const auto pin = textPosition("Home", FONT_MEDIUM_LOCAL, ink);
    const auto range = textPosition("320 m NW", FONT_LARGE_LOCAL, accentInk);
    const auto peer = textPosition("Alex", FONT_MEDIUM_LOCAL, ink);
    assert(pin && range && peer && pin->y < 90 && range->y < 90 && peer->y > 92);
    assert(pixelAt(445, 67) == accentInk);
    assert(!textPosition("No current GPS fix", FONT_SMALL_LOCAL));
    writePreview("home-saved.ppm");
#endif
    localHomeFix = home::Fix::NoFix;
    ownFresh = false;
    draw(Page::FindFamily);
    assert(snapshot.home.saved && !snapshot.home.hasDistance);
#ifndef CONTROLLER_ONLY
    assert(textPosition("Seeking GPS", FONT_MEDIUM_LOCAL, peachInk));
    assert(!textPosition("320 m NW", FONT_LARGE_LOCAL, accentInk));
    assert(pixelAt(445, 67) == barInk);
    writePreview("home-seeking.ppm");
#endif
    next(10);
    draw(Page::FindFamily);
    assert(snapshot.selected == 2 && findVisibleRows(snapshot.home.saved) == 2);
    assert(snapshot.locationTotal == 4 && snapshot.locations.size() == 2 && snapshot.locations.front().age == "1 min ago" &&
           snapshot.locations.back().age == "3 min ago");
    fixes.clear();
    db.nodes.pop_back();
    input(INPUT_BROKER_BACK);
    draw(Page::Reply);
    next(static_cast<int>(ReplyOption::Settings) - static_cast<int>(ReplyOption::FindFamily));
    select();
    draw(Page::Settings);
    select();
    draw(Page::Home);
    assert(snapshot.home.saved && snapshot.selected == 0);

    localHomeFix = home::Fix::NoFix;
    next();
    select();
    draw(Page::HomeConfirm);
    assert(snapshot.homeAction == HomeAction::Clear && snapshot.selected == 0);
#ifndef CONTROLLER_ONLY
    assert(textPosition("Clear Home?", FONT_LARGE_LOCAL, ink));
    assert(textPosition("Go back", FONT_MEDIUM_LOCAL, paper));
    assert(textPosition("Clear Home", FONT_MEDIUM_LOCAL, ink));
    writePreview("home-clear-confirm.ppm");
#endif
    select();
    draw(Page::Home);
    assert(snapshot.home.saved && homeClearCalls == 0);
    homeClearFails = true;
    reviewHomeAction();
    select();
    draw(Page::Home);
    assert(snapshot.home.saved && snapshot.homeIssue == HomeIssue::ClearFailed && homeClearCalls == 1);
    homeClearFails = false;
    reviewHomeAction();
    select();
    draw(Page::Home);
    assert(!snapshot.home.saved && snapshot.selected == 0 && homeClearCalls == 2);
    assert(fakeCanned.sent.size() == sentBefore && attachments == attachmentsBefore && radioQueries.size() == radioQueriesBefore);
    assert(!sharing);
    freshChat();
}

void checkBrightnessSettings()
{
    freshChat();
    findingChanges.clear();
    const auto reads = navigationReads;
    select();
    next(static_cast<int>(ReplyOption::Settings));
    select();
    draw(Page::Settings);
    assert(snapshot.selected == 0);
    next();
    select();
    draw(Page::Brightness);
    assert(snapshot.selected == 1 && snapshot.brightnessMode == brightness::Mode::Normal);
#ifndef CONTROLLER_ONLY
    assert(textPosition("Low", FONT_MEDIUM_LOCAL));
    assert(textPosition("Normal", FONT_MEDIUM_LOCAL));
    assert(textPosition("Outdoor", FONT_MEDIUM_LOCAL));
#endif
    next();
    failBrightnessSave = true;
    select();
    draw(Page::Brightness);
    assert(snapshot.selected == 2 && snapshot.settingsFailed && savedBrightness == brightness::Mode::Normal);
    failBrightnessSave = false;
    select();
    activeBrightness = {brightness::Mode::Low, brightness::Reason::Battery};
    draw(Page::Brightness);
    assert(!snapshot.settingsFailed && savedBrightness == brightness::Mode::Outdoor);
    input(INPUT_BROKER_BACK);
    draw(Page::Settings);
    assert(snapshot.selected == 1);
    select();
    draw(Page::Brightness);
    assert(snapshot.selected == 2 && snapshot.brightnessMode == brightness::Mode::Outdoor);
    assert(findingChanges.empty() && navigationReads == reads);
    savedBrightness = brightness::Mode::Normal;
    activeBrightness = {};
    freshChat();
}

void checkChatHistory()
{
    freshChat();
    useHistory = true;
    historyWrites = 0;
    archiveScope.clear();
    archiveMessages.clear();
    reminderReceipts.clear();
    const auto firstSendId = 91 + fakeCanned.sent.size();
    sendFromChat("Already relayed");
    ui::onDelivery(firstSendId, true);
    sharing = true;
    sentStatus = location::ShareStatus::Queued;
    sendFromChat("Queued while resetting");
    sharing = false;
    sentStatus = location::ShareStatus::Off;
    const auto sends = fakeCanned.sent.size();
    const auto attached = attachments;
    assert(snapshot.messages.size() == 2 && snapshot.messages.back().delivery == Delivery::Pending &&
           snapshot.messages.back().location == LocationStatus::Queued);

    auto wrong = packet("Must not save a public text");
    wrong.channel = 0;
    const auto beforeIncoming = historyWrites;
    ui::onFamilyMessage(wrong);
    assert(historyWrites == beforeIncoming && reminderReceipts.empty());
    ui::setScreenAwake(false);
    const std::string text = u8"Here at the park 👋";
    const auto inbound = packet(text);
    ui::onFamilyMessage(inbound);
    assert(historyWrites == beforeIncoming + 1 && reminderReceipts.size() == 1);
    auto &family = channels.slots[2];
    const auto originally = family.role;
    const auto restore = [&] {
        // Simulate discarding the complete live chat state before the next display.
        family.role = meshtastic_Channel_Role_DISABLED;
        draw(Page::Setup);
        assert(snapshot.messages.empty());
        family.role = originally;
        ui::setScreenAwake(true);
        draw(Page::Chat);
    };
    restore();
    assert(snapshot.messages.size() == 3 && snapshot.messages[0].delivery == Delivery::Relayed);
    assert(snapshot.messages[1].delivery == Delivery::Unconfirmed && snapshot.messages[1].location == LocationStatus::TxUnconfirmed);
    assert(snapshot.messages.back().text == text && snapshot.messages.back().sender == "Alex" &&
           snapshot.messages.back().unread != UnreadState::Read);
    assert(fakeCanned.sent.size() == sends && attachments == attached && reminderReceipts.size() == 1);

    ui::onDelivery(firstSendId + 1, true);
    ui::onFamilyMessage(inbound);
    draw(Page::Chat);
    assert(snapshot.messages.size() == 3 && snapshot.messages[1].delivery == Delivery::Unconfirmed && reminderReceipts.size() == 1);
    assert(historyWrites == beforeIncoming + 1);

#ifndef CONTROLLER_ONLY
    ++reminderInputGeneration;
    draw(Page::Chat);
    assert(historyWrites == beforeIncoming + 2);
    restore();
    assert(snapshot.messages.back().unread == UnreadState::Read && reminderReceipts.size() == 1);
#endif

    // Packet IDs belong to a sender, not to the whole channel.
    auto otherSender = inbound;
    otherSender.from = inbound.from + 1;
    ui::onFamilyMessage(otherSender);
    draw(Page::Chat);
    assert(snapshot.messages.size() == 4 && reminderReceipts.size() == 2);

    // A draft is neither transmitted nor saved.
    type("Not yet sent");
    draw(Page::Compose);
    const auto beforeReset = historyWrites;
    restore();
    assert(snapshot.messages.size() == 4 && snapshot.draft.empty() && historyWrites == beforeReset);
    assert(fakeCanned.sent.size() == sends && attachments == attached);

    auto valid = archiveMessages;
    std::deque<ChatMessage> decoded;
    assert(historyCodec::decode(valid, decoded) && decoded.size() == 4);
    valid.pop_back();
    assert(!historyCodec::decode(valid, decoded) && decoded.size() == 4);
    ++family.settings.psk.bytes[0];
    draw(Page::Chat);
    assert(snapshot.messages.empty());
    --family.settings.psk.bytes[0];
    draw(Page::Chat);
    assert(snapshot.messages.size() == 4 && fakeCanned.sent.size() == sends && reminderReceipts.size() == 2);

    // Unsupported or torn history can't show a partial chat.
    archiveMessages.pop_back();
    restore();
    assert(snapshot.messages.empty() && reminderReceipts.size() == 2);
    useHistory = false;
    archiveMessages.clear();
    freshChat();
}

void checkReminderVisibility()
{
    freshChat();
    reminderReceipts.clear();
    ui::onFamilyMessage(packet("  \t\n"));
    auto outsideFamily = packet("Another channel");
    outsideFamily.channel = 1;
    ui::onFamilyMessage(outsideFamily);
    assert(reminderReceipts.empty());

    const auto visible = packet("Visible in Family chat");
    ui::onFamilyMessage(visible);
    assert(reminderReceipts.back() == std::make_pair(visible.id, true));
    const auto beforeVisible = reminderReads;
    draw(false);
    assert(reminderReads == beforeVisible);
    ui::onFramePresented();
    assert(reminderReads == beforeVisible + 1);

    freshChat();
    ui::setScreenAwake(false);
    const auto hidden = packet("Received while asleep");
    ui::onFamilyMessage(hidden);
    assert(reminderReceipts.back() == std::make_pair(hidden.id, false));
    const auto beforeWake = reminderReads;
    ui::setScreenAwake(true);
    draw(Page::Chat);
    assert(reminderReads == beforeWake); // A background repaint does not count.
    ++reminderInputGeneration; // The first physical wake key can be swallowed by the broker.
    draw(Page::Chat);
    assert(reminderReads == beforeWake + 1);

    freshChat();
    select();
    const auto inMenu = packet("Reply menu was open");
    ui::onFamilyMessage(inMenu);
    assert(reminderReceipts.back() == std::make_pair(inMenu.id, false));
    const auto beforeMenu = reminderReads;
    draw(Page::Reply);
    assert(reminderReads == beforeMenu);
    input(INPUT_BROKER_BACK);
    draw(Page::Chat);
    assert(reminderReads == beforeMenu + 1);

    freshChat();
    fakeScreen.overlayShowing = true;
    const auto covered = packet("Received while covered");
    ui::onFamilyMessage(covered);
    assert(reminderReceipts.back() == std::make_pair(covered.id, false));
    const auto beforeOverlay = reminderReads;
    ++reminderInputGeneration;
    draw(Page::Chat);
    assert(reminderReads == beforeOverlay);
    fakeScreen.overlayShowing = false;
    draw(Page::Chat);
    assert(reminderReads == beforeOverlay + 1);

    freshChat();
    ui::setScreenAwake(false);
    for (int i = 0; i < 8; ++i)
        incoming("Hidden for scrolling " + std::to_string(i));
    const auto beforeScroll = reminderReads;
    ui::setScreenAwake(true);
    ++reminderInputGeneration;
    draw(Page::Chat);
    assert(reminderReads == beforeScroll); // Older unread rows are still off screen.
    for (int i = 0; i < 30; ++i) {
        previous();
        draw(Page::Chat);
    }
    assert(reminderReads > beforeScroll);
    freshChat();
}

void checkRandomizedInteractions()
{
    freshChat();
    std::mt19937 generator(0x727B1F59);
    constexpr std::array events{INPUT_BROKER_USER_PRESS, INPUT_BROKER_ALT_PRESS, INPUT_BROKER_SELECT,
                                INPUT_BROKER_BACK, INPUT_BROKER_CANCEL, INPUT_BROKER_ANYKEY};
    for (int step = 0; step < 1600; ++step) {
        const auto action = generator() % 14;
        const auto before = snapshot.page;
        const auto selected = snapshot.selected;
        const auto previousDraft = snapshot.draft;
        const auto previousSends = fakeCanned.sent.size();
        const auto previousSaves = saveAttempts;
        const auto sizeBefore = snapshot.messages.size();
        if (action < events.size() && events[action] == INPUT_BROKER_SELECT) {
            select();
        } else if (action < events.size()) {
            input(events[action], ' ' + generator() % 95);
        } else if (action < 10) {
            std::string bytes(1 + generator() % sizeof(PacketData{}.payload.bytes), 'A');
            for (size_t index = 1; index < bytes.size(); ++index)
                bytes[index] = static_cast<char>(generator() % 256);
            auto msg = packet(bytes);
            if (action == 9)
                msg.channel = 0;
            ui::onFamilyMessage(msg);
        } else if (action == 10) {
            fakeScreen.overlayShowing = true;
            draw();
            fakeScreen.overlayShowing = false;
        } else if (action == 11) {
            ui::resetToHome();
        } else if (action == 12) {
            const bool changed = step % 4 == 0;
            if (changed)
                ++channels.slots[2].settings.psk.bytes[0];
            nowMs += generator() % 8000;
        } else if (fakeCanned.sent.size() != 0) {
            ui::onDelivery(90 + fakeCanned.sent.size(), generator() % 2 != 0);
        }
        draw();
        if (snapshot.page == Page::Chat)
            draw();
        assert(snapshot.messages.size() <= 40 && snapshot.draft.size() <= MAX_TEXT_LENGTH);
        if (action == 9)
            assert(snapshot.messages.size() == sizeBefore);
        // This fixture changes only the first byte of a synthetic 16-byte key.
        // When that byte wraps, the all-zero key sends the Pager to setup.
        if (action == 11) {
            const auto expected = channels.slots[2].settings.psk.bytes[0] ? Page::Chat : Page::Setup;
            assert(snapshot.page == expected && snapshot.draft.empty());
        }
        if (fakeCanned.sent.size() != previousSends) {
            assert(action == 2 && before == Page::Confirm && selected == 1);
            assert(fakeCanned.sent.size() == previousSends + 1 && fakeCanned.sent.back() == previousDraft);
            assert(fakeCanned.channel == 2 && fakeCanned.dest == NODENUM_BROADCAST);
        }
        if (saveAttempts != previousSaves) {
            assert(action == 2 && before == Page::Notifications && saveAttempts == previousSaves + 1);
            assert(static_cast<int>(savedMode) == selected);
        }
        if (snapshot.page == Page::Chat) {
            assert(snapshot.scroll >= 0 && snapshot.scroll <= snapshot.maxScroll);
            assert(!snapshot.follow || (snapshot.scroll == snapshot.maxScroll && !snapshot.unread));
        }
    }
}

void checkEmojiPicker()
{
    freshChat();
    const auto sends = fakeCanned.sent.size();
    const std::string draft = "Meet me by the gate";
    const auto holdSpace = [] { input(INPUT_BROKER_ANYKEY, INPUT_BROKER_MSG_EMOTE_LIST); };
    holdSpace();
    draw(Page::Chat);
    assert(!ui::emojiComposeScope());
    select();
    holdSpace();
    draw(Page::Reply);
    select();
    holdSpace();
    draw(Page::Quick);
    input(INPUT_BROKER_BACK);
    next();
    select();
    holdSpace();
    draw(Page::Compose);
    const auto firstScope = ui::emojiComposeScope();
    assert(firstScope && snapshot.draft.empty());
    type(draft);
    draw(Page::Compose);
    assert(snapshot.draft == draft && ui::emojiComposeScope() == firstScope);
    fakeScreen.overlayShowing = true;
    assert(!ui::emojiComposeScope());
    holdSpace();
    draw(Page::Compose);
    fakeScreen.overlayShowing = false;
    assert(!ui::emojiComposeScope());
    draw(Page::Compose);
    assert(ui::emojiComposeScope() && ui::emojiComposeScope() != firstScope);
#ifndef CONTROLLER_ONLY
    const auto closedDraftPosition = textPosition(draft, FONT_MEDIUM_LOCAL, ink);
    const auto composeReview = textPosition("Review", FONT_MEDIUM_LOCAL);
    assert(closedDraftPosition && composeReview && composeReview->y > 186);
    assert(textPosition("Hold Space for emoji", FONT_SMALL_LOCAL));
#endif

    holdSpace();
    assert(!ui::emojiComposeScope());
    select();
    draw(Page::Emoji);
    assert(snapshot.draft == draft && snapshot.emojiPage == 0 && snapshot.selected == 0);
#ifndef CONTROLLER_ONLY
    const auto colorsIn = [](int left, int top, int right, int bottom) {
        std::set<uint16_t> colors;
        for (int y = top; y < bottom; ++y)
            for (int x = left; x < right; ++x)
                colors.insert(pixelAt(x, y));
        return colors.size();
    };
    const auto pageCue = textPosition("Favorites  1 / " + std::to_string(emoji::pageCount()), FONT_SMALL_LOCAL);
    const auto selectionCue = textPosition("Thumbs up", FONT_MEDIUM_LOCAL);
    const auto insert = textPosition("Insert", FONT_MEDIUM_LOCAL);
    assert(pageCue && pageCue->y >= 157 && pageCue->y < 186);
    assert(selectionCue && selectionCue->y >= 157 && selectionCue->y < 186);
    assert(textPosition(draft, FONT_MEDIUM_LOCAL, ink) == closedDraftPosition);
    assert(closedDraftPosition->y >= 48 && closedDraftPosition->y < 117);
    assert(insert && insert->x > 351 && insert->y > 186 && !textPosition("Review", FONT_MEDIUM_LOCAL));
    assert(!textPosition("Red heart", FONT_MEDIUM_LOCAL));
    assert(pixelAt(22, 121) == accentInk && pixelAt(23, 122) == focusInk);
    assert(pixelAt(79, 121) == paper);
    for (int i = 0; i < 8; ++i) {
        const int x = 26 + i * 57;
        assert(colorsIn(x, 125, x + 28, 153) > 6);
    }
    const auto initialPixels = display.pixels;
    writePreview("emoji-picker.ppm");
    fakeScreen.overlayShowing = true;
    draw(Page::Emoji);
    const auto *thumb = graphics::EmoteRenderer::findEmoteByLabel(u8"👍");
    assert(thumb && emotePosition(*thumb, 28) && textPosition(draft, FONT_MEDIUM_LOCAL) == closedDraftPosition);
    fakeScreen.overlayShowing = false;
    draw(Page::Emoji);
#endif
    previous();
    draw(Page::Emoji);
    assert(snapshot.emojiPage == 0 && snapshot.selected == 0);
    next(8);
    draw(Page::Emoji);
    assert(snapshot.emojiPage == 1 && snapshot.selected == 0);
#ifndef CONTROLLER_ONLY
    assert(textPosition("Smiles  2 / " + std::to_string(emoji::pageCount()), FONT_SMALL_LOCAL));
    assert(display.pixels != initialPixels);
#endif
    previous();
    draw(Page::Emoji);
    assert(snapshot.emojiPage == 0 && snapshot.selected == 7);
#ifndef CONTROLLER_ONLY
    assert(textPosition("House", FONT_MEDIUM_LOCAL));
#endif
    next(200);
    draw(Page::Emoji);
    const auto lastPage = emoji::pageCount() - 1;
    assert(snapshot.emojiPage == lastPage && snapshot.selected == static_cast<int>(emoji::pageAt(lastPage).count) - 1);
    input(INPUT_BROKER_BACK);
    draw(Page::Compose);
    assert(snapshot.draft == draft && fakeCanned.sent.size() == sends);

    holdSpace();
    draw(Page::Emoji);
    next();
    draw(Page::Emoji);
#ifndef CONTROLLER_ONLY
    assert(textPosition("Red heart", FONT_MEDIUM_LOCAL));
#endif
    select();
    draw(Page::Compose);
    assert(snapshot.draft == draft + u8"❤️" && fakeCanned.sent.size() == sends);
#ifndef CONTROLLER_ONLY
    assert(colorsIn(24, 54, 260, 73) > 6);
    writePreview("compose.ppm");
    type("Z");
    draw(Page::Compose);
    const auto colorAdvance = textPosition("Z", FONT_MEDIUM_LOCAL);
    assert(colorAdvance);
    fakeScreen.overlayShowing = true;
    draw(Page::Compose);
    assert(textPosition("Z", FONT_MEDIUM_LOCAL) == colorAdvance);
    size_t consumed = 0;
    const auto *heart = graphics::EmoteRenderer::findEmoteAt(snapshot.draft, draft.size(), consumed);
    assert(heart && consumed == sizeof(u8"❤️") - 1 && emotePosition(*heart));
    fakeScreen.overlayShowing = false;
    input(INPUT_BROKER_BACK);
#endif
    input(INPUT_BROKER_BACK);
    draw(Page::Compose);
    assert(snapshot.draft == draft);
    holdSpace();
    draw(Page::Emoji);
    select();
    draw(Page::Compose);
    assert(snapshot.draft == draft + u8"👍" && fakeCanned.sent.size() == sends);
    select();
    holdSpace();
    draw(Page::Confirm);
    assert(snapshot.selected == 1 && fakeCanned.sent.size() == sends);
    next();
#ifndef CONTROLLER_ONLY
    draw(Page::Confirm);
    assert(textPosition("Send to Family?", FONT_LARGE_LOCAL));
    assert(textPosition(draft, FONT_MEDIUM_LOCAL, ink));
    assert(textPosition("Go back", FONT_MEDIUM_LOCAL));
    const auto send = textPosition("Send", FONT_MEDIUM_LOCAL);
    assert(send && send->x > 358 && send->y > 186);
    writePreview("send-review.ppm");
#endif
    select();
    draw(Page::Chat);
    assert(fakeCanned.sent.size() == sends + 1 && fakeCanned.sent.back() == draft + u8"👍");
#ifndef CONTROLLER_ONLY
    const auto sentLine = textPosition(draft, FONT_MEDIUM_LOCAL, ink);
    assert(sentLine && colorsIn(sentLine->x, sentLine->y - 4, 468, sentLine->y + 15) > 6);
#endif

    const std::string nearlyFull = std::string(MAX_TEXT_LENGTH - 5, 'X') + " END";
    type(nearlyFull);
    draw(Page::Compose);
    holdSpace();
    draw(Page::Emoji);
#ifndef CONTROLLER_ONLY
    const auto draftEnd = textPosition("END", FONT_MEDIUM_LOCAL, ink);
    assert(draftEnd && draftEnd->y >= 86 && draftEnd->y < 117);
#endif
    select();
    draw(Page::Emoji);
    assert(snapshot.emojiFull && snapshot.draft == nearlyFull && fakeCanned.sent.size() == sends + 1);
#ifndef CONTROLLER_ONLY
    assert(textPosition("No room for this emoji", FONT_SMALL_LOCAL));
    assert(textPosition("END", FONT_MEDIUM_LOCAL, ink) == draftEnd);
#endif
    input(INPUT_BROKER_CANCEL);
    draw(Page::Compose);
    assert(snapshot.draft == nearlyFull);
    for (size_t i = 1; i < sizeof(u8"👍") - 1; ++i)
        input(INPUT_BROKER_BACK);
    holdSpace();
    draw(Page::Emoji);
    select();
    draw(Page::Compose);
    assert(snapshot.draft.size() == MAX_TEXT_LENGTH && snapshot.draft.substr(MAX_TEXT_LENGTH - 4) == u8"👍");
    input(INPUT_BROKER_BACK);
    draw(Page::Compose);
    assert(snapshot.draft == nearlyFull.substr(0, MAX_TEXT_LENGTH - 4));
    const auto awakeScope = ui::emojiComposeScope();
    ui::setScreenAwake(false);
    assert(!ui::emojiComposeScope());
    ui::setScreenAwake(true);
    draw(Page::Compose);
    assert(ui::emojiComposeScope() && ui::emojiComposeScope() != awakeScope);
    ui::resetToHome();
}

void checkFullColorSurfaces()
{
    freshChat();
    const auto sends = fakeCanned.sent.size();
    const std::string rain = u8"🌧️";
    const std::string moon = u8"🌔";
    const std::string headphones = u8"🎧";
    const auto findOnPicker = [](std::string_view glyph) {
        input(INPUT_BROKER_ANYKEY, INPUT_BROKER_MSG_EMOTE_LIST);
        draw(Page::Emoji);
        int steps = 0;
        for (size_t index = 0; index < emoji::pageCount(); ++index) {
            const auto &page = emoji::pageAt(index);
            for (size_t item = 0; item < page.count; ++item, ++steps) {
                if (glyph == page.entries[item].utf8) {
                    next(steps);
                    draw(Page::Emoji);
                    assert(snapshot.emojiPage == index && snapshot.selected == static_cast<int>(item));
                    return;
                }
            }
        }
        assert(false);
    };
#ifndef CONTROLLER_ONLY
    const auto assertColorArt = [](std::string_view glyph, int left, int top, int right, int bottom) {
        namespace art = graphics::PagerFamilyEmojiArt;
        const auto *sprite = art::find(glyph);
        assert(sprite);
        std::set<uint16_t> palette;
        for (std::size_t y = 0; y < art::SIZE; ++y) {
            for (std::size_t x = 0; x < art::SIZE; ++x) {
                const auto sample = art::pixelAt(*sprite, x, y);
                if (sample.alpha == 255 && sample.rgb565 != paper && sample.rgb565 != barInk &&
                    sample.rgb565 != focusInk && sample.rgb565 != ink && sample.rgb565 != accentInk)
                    palette.insert(sample.rgb565);
            }
        }
        std::set<uint16_t> painted;
        for (int y = top; y < bottom; ++y)
            for (int x = left; x < right; ++x)
                if (palette.count(pixelAt(x, y)))
                    painted.insert(pixelAt(x, y));
        assert(painted.size() >= 2);
    };
    const auto assertPickerArt = [&](std::string_view category) {
        const auto &page = emoji::pageAt(snapshot.emojiPage);
        assert(category == page.category);
        for (size_t i = 0; i < page.count; ++i) {
            const int left = 12 + static_cast<int>(i) * 57;
            assertColorArt(page.entries[i].utf8, left + 14, 125, left + 43, 154);
        }
    };
#endif

    type("Forecast ");
    draw(Page::Compose);
    findOnPicker(rain);
#ifndef CONTROLLER_ONLY
    assertPickerArt("Weather");
    assert(textPosition("Rain", FONT_MEDIUM_LOCAL, ink));
    writePreview("full-color-picker.ppm");
#endif
    select();
    draw(Page::Compose);
    assert(snapshot.draft == "Forecast " + rain);
    type(" ");
    findOnPicker(moon);
#ifndef CONTROLLER_ONLY
    assertPickerArt("Moons");
#endif
    input(INPUT_BROKER_BACK);
    draw(Page::Compose);
    assert(snapshot.draft == "Forecast " + rain + " ");
    findOnPicker(moon);
    select();
    draw(Page::Compose);
    const std::string message = "Forecast " + rain + " " + moon;
    assert(snapshot.draft == message && fakeCanned.sent.size() == sends);
#ifndef CONTROLLER_ONLY
    assertColorArt(rain, 77, 54, 178, 78);
    assertColorArt(moon, 77, 54, 178, 78);
#endif

    select();
    draw(Page::Confirm);
    assert(snapshot.selected == 1 && fakeCanned.sent.size() == sends && snapshot.draft == message);
#ifndef CONTROLLER_ONLY
    assertColorArt(rain, 77, 54, 178, 78);
    assertColorArt(moon, 77, 54, 178, 78);
    assert(pixelAt(366, 190) == accentInk && pixelAt(250, 190) == barInk);
    writePreview("full-color-send.ppm");
#endif
    select();
    draw(Page::Chat);
    assert(fakeCanned.sent.size() == sends + 1 && fakeCanned.sent.back() == message);
#ifndef CONTROLLER_ONLY
    assertColorArt(rain, 165, 53, 270, 84);
    assertColorArt(moon, 165, 53, 270, 84);
#endif
    incoming("Bring headphones " + headphones);
    draw(Page::Chat);
    assert(snapshot.messages.back().text == "Bring headphones " + headphones);
#ifndef CONTROLLER_ONLY
    const auto received = textPosition("Bring headphones", FONT_MEDIUM_LOCAL, ink);
    assert(received);
    assertColorArt(headphones, 190, received->y - 4, 330, received->y + 16);
#endif
}

void checkDeskChatColumns()
{
    freshChat();
    incoming(u8"At the playground now. We can meet by the gate. 👋");
    draw(Page::Chat);
    type("On my way");
    draw(Page::Compose);
    select();
    draw(Page::Confirm);
    next();
    select();
    draw(Page::Chat);
    ui::onDelivery(90 + fakeCanned.sent.size(), true);
    draw(Page::Chat);
    ui::setScreenAwake(false);
    incoming(u8"See you there! ❤️");
    ui::setScreenAwake(true);
    draw(Page::Chat);
#ifndef CONTROLLER_ONLY
    assert(textPosition("Text relayed on mesh", FONT_SMALL_LOCAL));
    const auto newest = textPosition("See you there!", FONT_MEDIUM_LOCAL, ink);
    const auto newBadge = textPosition("NEW", FONT_SMALL_LOCAL, peachInk);
    assert(newest && newBadge && newBadge->x > 420 && std::abs(newBadge->y - newest->y) < 7);
    assert(snapshot.messages.back().unread == UnreadState::Presented);
    assert(pixelAt(8, newest->y) == accentInk && pixelAt(461, newest->y + 3) == peachInk);
    writePreview("desk-chat.ppm");

    incoming("I can see the gate.");
    draw(Page::Chat);
    const auto unreadMessage = textPosition("See you there!", FONT_MEDIUM_LOCAL, ink);
    const auto activeMessage = textPosition("I can see the gate.", FONT_MEDIUM_LOCAL, ink);
    const auto unreadBadge = textPosition("NEW", FONT_SMALL_LOCAL, peachInk);
    assert(unreadMessage && activeMessage && unreadBadge && std::abs(unreadMessage->y - unreadBadge->y) < 7);
    assert(unreadMessage->y < activeMessage->y && pixelAt(8, unreadMessage->y) == paper);
    assert(pixelAt(8, activeMessage->y) == accentInk && pixelAt(461, activeMessage->y + 3) == focusInk);
    assert(snapshot.messages.back().unread == UnreadState::Read);
    const auto height = snapshot.messages[snapshot.messages.size() - 2].heightPx;
    draw(Page::Chat);
    assert(textPosition("NEW", FONT_SMALL_LOCAL, peachInk));
    ++reminderInputGeneration;
    next();
    draw(Page::Chat);
    assert(!textPosition("NEW", FONT_SMALL_LOCAL));
    assert(snapshot.messages[snapshot.messages.size() - 2].heightPx == height);

    freshChat();
    ui::setScreenAwake(false);
    for (int i = 0; i < 8; ++i)
        incoming("Hidden report " + std::to_string(i));
    ui::setScreenAwake(true);
    draw(Page::Chat);
    assert(snapshot.messages.front().unread == UnreadState::Unread && snapshot.messages.back().unread == UnreadState::Presented);
    ++reminderInputGeneration;
    next();
    draw(Page::Chat);
    assert(snapshot.messages.front().unread == UnreadState::Unread && snapshot.messages.back().unread == UnreadState::Read);
#endif

    meshtastic_NodeInfoLite longName;
    longName.num = 53;
    std::strcpy(longName.user.long_name, "WWWWWWWWWWWWWWWWWWWWWWWWWWWW");
    db.nodes.push_back(longName);
    freshChat();
    auto message = packet(std::string(85, 'W'));
    message.from = longName.num;
    ui::onFamilyMessage(message);
    draw(Page::Chat);
    assert(snapshot.messages.size() == 1 && snapshot.messages.front().heightPx >= 85);
    assert(snapshot.messages.front().sender == longName.user.long_name);
#ifndef CONTROLLER_ONLY
    for (int y = 48; y < 182; ++y) {
        for (int x = 103; x < 111; ++x)
            assert(pixelAt(x, y) != ink);
        for (int x = 424; x < 472; ++x)
            assert(pixelAt(x, y) != ink);
    }
    const auto *font = FONT_MEDIUM_LOCAL;
    const size_t nameWidth = 111 - 16 - 8;
    const auto advance = [&](char c) { return font[4 + 4 * (c - font[2]) + 3]; };
    const auto kept = (nameWidth - 3 * advance('.')) / advance('W');
    const auto shortened = textPosition(std::string(kept, 'W') + "...", font, ink);
    assert(shortened && shortened->x >= 16 && shortened->x < 22);
#endif
    db.nodes.pop_back();
}

#ifndef CONTROLLER_ONLY
void checkMessageLayoutCache()
{
    std::deque<ChatMessage> editable{
        {u8"Are we still meeting at the park? 👍", "Alex", false, Delivery::None, 0, 1,
         LocationStatus::Off, UnreadState::Unread},
        {std::string(98, 'i'), "", true, Delivery::Pending},
    };
    auto transcript = editable;
    const std::vector<std::string> presets;
    const std::string draft;
    const auto chatFrame = [&](std::deque<ChatMessage> &messages, bool immutableText) {
        return Frame{Page::Chat, messages, presets, draft, 0, 0, false, false, false, false, 0, false, -1, false,
                     false, LocationStatus::Off, nullptr, false, UINT32_MAX, true,
                     graphics::PagerFamilyLocation::ReceiveStatus::Waiting, 0, false, false, true, {}, {},
                     HomeAction::Save, HomeIssue::None, immutableText};
    };
    auto fresh = chatFrame(editable, false);
    auto cached = chatFrame(transcript, true);
    // Compare the same clipped transcript with a halfword-aligned buffer and a word-aligned one.
    TFTDisplay freshDisplay(true);
    TFTDisplay cachedDisplay;
    assert(reinterpret_cast<uintptr_t>(freshDisplay.familyDrawBuffer()) % 4 == 2);
    assert(reinterpret_cast<uintptr_t>(cachedDisplay.familyDrawBuffer()) % 4 == 0);
    const auto compare = [&](int scrollY, bool overlay, bool trackRead) {
        fresh.scrollY = cached.scrollY = scrollY;
        fresh.showStockOverlay = cached.showStockOverlay = overlay;
        fresh.trackReadVisibility = cached.trackReadVisibility = trackRead;
        const int freshMaximum = drawFirmwarePixels(&freshDisplay, 0, 0, fresh);
        const int cachedMaximum = drawFirmwarePixels(&cachedDisplay, 0, 0, cached);
        assert(freshMaximum == cachedMaximum && freshDisplay.pixels == cachedDisplay.pixels);
        for (size_t i = 0; i < editable.size(); ++i) {
            assert(editable[i].heightPx == transcript[i].heightPx);
            assert(editable[i].unread == transcript[i].unread);
        }
        return cachedMaximum;
    };

    compare(0, true, false);
    assert(transcript.front().unread == UnreadState::Unread);
    compare(0, false, true);
    assert(transcript.front().unread == UnreadState::Presented);
    assert(editable.back().cachedBodyLines == 0 && transcript.back().cachedBodyLines > 0);
    const auto bodyLines = transcript.back().cachedBodyLines;
    const auto originalHeight = transcript.back().heightPx;

    editable.back().delivery = transcript.back().delivery = Delivery::Relayed;
    compare(0, false, true);
    assert(transcript.back().heightPx == originalHeight);
    editable.back().location = transcript.back().location = LocationStatus::Queued;
    compare(0, false, true);
    const auto locationHeight = transcript.back().heightPx;
    assert(locationHeight > originalHeight && transcript.back().cachedBodyLines == bodyLines);

    editable.back().text.assign(editable.back().text.size(), 'W');
    transcript.back() = editable.back();
    const int maximum = compare(0, false, true);
    assert(maximum > 0 && transcript.back().cachedBodyLines > bodyLines);
    compare(maximum, false, true);

    const int evictedHeight = transcript.front().heightPx;
    editable.pop_front();
    transcript.pop_front();
    editable.push_back({"A new message", "Alex"});
    transcript.push_back(editable.back());
    assert(transcript.back().cachedBodyLines == 0);
    compare(std::max(0, maximum - evictedHeight), false, true);
    assert(transcript.back().cachedBodyLines == 1);
}

void checkTypingTraffic()
{
    freshChat();
    select();
    next();
    select();
    draw(Page::Compose);
    const std::string message = "Meet me by the gate";
    const auto stripStart = replay.stripBytes;
    const auto panelStart = replay.panel.bytes;
    for (const char key : message) {
        input(INPUT_BROKER_ANYKEY, key);
        draw(Page::Compose);
    }
    assert(snapshot.draft == message);
    const auto changed = replay.panel.bytes - panelStart;
    const auto strip = replay.stripBytes - stripStart;
    assert(changed > 0 && changed < strip / 4);
    const auto writes = replay.panel.writes;
    draw(Page::Compose);
    assert(replay.panel.writes == writes);
    std::cout << "Typed 19 characters. Pixel bytes: " << strip << " full-width vs " << changed << " dirty.\n";
    input(INPUT_BROKER_CANCEL);
    ui::resetToHome();
}
#endif

int main()
{
    meshtastic_NodeInfoLite alex;
    alex.num = 1;
    std::strcpy(alex.user.long_name, "Alex");
    db.nodes.push_back(alex);
    checkFilteringAndAlignment();
    checkScrollingAndLayout();
    checkTypingAndReconfiguration();
    checkLongUnbrokenText();
    checkNotifications();
    checkControlCues();
    checkStockOverlay();
    checkBattery();
    checkWakeAndEviction();
    checkReviewCannotBeSkipped();
    checkMultipleRelays();
    checkEdgePayloads();
    checkQuickReplyFiltering();
    checkLocationControls();
    checkFindFamily();
    checkHome();
    checkBrightnessSettings();
    checkEmojiPicker();
    checkFullColorSurfaces();
    checkDeskChatColumns();
    checkChatHistory();
    checkReminderVisibility();
#ifndef CONTROLLER_ONLY
    checkMessageLayoutCache();
    checkTypingTraffic();
#endif
    checkRandomizedInteractions();
#ifdef CONTROLLER_ONLY
    std::cout << "Pager Family controller checks passed\n";
#else
    checkDisplayEdges();
    std::cout << "Replayed " << replay.frames << " RGB565 frames. Pixel bytes: " << replay.stripBytes
              << " full-width vs " << replay.panel.bytes << " in " << replay.panel.writes << " dirty windows.\n";
    std::cout << "Pager Family controller and rendered RGB565 chat checks passed\n";
#endif
}

#include "configuration.h"
#include "graphics/PagerFamilyChatView.h"
#include "graphics/PagerFamilyEmoji.h"
#include "graphics/TFTDisplay.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <iostream>

using namespace graphics::PagerFamilyChatView;
namespace emoji = graphics::PagerFamilyEmoji;

namespace
{

enum class Scenario { Idle, Inbox, Scroll, Arrival, Compose, Picker };
constexpr std::array scenarios{Scenario::Idle, Scenario::Inbox, Scenario::Scroll, Scenario::Arrival, Scenario::Compose, Scenario::Picker};
constexpr std::array names{"idle", "inbox", "scroll", "arrival", "compose", "picker"};

struct Fixture {
    TFTDisplay display;
    std::deque<ChatMessage> messages;
    std::vector<std::string> presets;
    std::string draft = u8"Look for us outside by the first picnic table. 🙂 I am wearing my blue hat. "
                        u8"If it starts raining, let's wait under the awning and check again in five minutes. ☔ ";
    Frame frame{Page::Chat, messages, presets, draft, 0, 0, true, false, false, false, 0, false,
                78, false, false, LocationStatus::Off, nullptr, false, UINT32_MAX, true,
                graphics::PagerFamilyLocation::ReceiveStatus::Waiting, 0, false, false, true, {}, {},
                HomeAction::Save, HomeIssue::None};

    explicit Fixture(Scenario scenario)
    {
        frame.immutableMessageText = true;
        if (scenario == Scenario::Inbox || scenario == Scenario::Scroll || scenario == Scenario::Arrival) {
            const std::array messagesByLength{
                u8"I am at the library. 👍",
                u8"Are we still meeting by the door or do you want to meet near the table? 🌧️",
                u8"Sounds good. I will be there in a few minutes. 🙂 Let me know if you need "
                u8"anything before I leave. I remember the blue bag, too. ❤️",
                u8"Look by the water bottle for the extra supplies. If I do not hear back, I will check in "
                u8"again after we get inside. Thanks! 🏠\nI did not see the map earlier. ↘️",
                u8"Ça va? 🖖 👍 🏠 ☀️ 🔥 😊 😊 👍 😅 🌡️ 🌑"
            };
            for (int i = 0; i < 40; ++i) {
                const bool outgoing = i % 3 == 0;
                const auto delivery = !outgoing ? Delivery::None : i % 2 ? Delivery::Relayed : Delivery::Pending;
                const auto location = outgoing && i % 5 == 0 ? LocationStatus::Queued : LocationStatus::Off;
                messages.push_back({messagesByLength[i % messagesByLength.size()], i % 2 ? "Alex" : "Mia", outgoing,
                                    delivery, 0, static_cast<uint32_t>(i + 1), location,
                                    !outgoing && i % 3 == 1 ? UnreadState::Unread : UnreadState::Read});
            }
        }
    }

    int paint(Scenario scenario, unsigned step, bool visibility = false)
    {
        switch (scenario) {
        case Scenario::Idle:
        case Scenario::Inbox:
            break;
        case Scenario::Scroll:
            frame.followLatest = false;
            frame.scrollY = step * 26 % 1900;
            frame.unread = step % 7 == 0;
            break;
        case Scenario::Arrival:
            messages.pop_front();
            messages.push_back({step % 2 ? u8"Just leaving the library. See you at the gate. 👋" : u8"Here now! 👍",
                                "Alex", false, Delivery::None, 0, step + 100, LocationStatus::Off, UnreadState::Unread});
            break;
        case Scenario::Compose:
            frame.page = Page::Compose;
            frame.location = LocationStatus::Ready;
            frame.gpsFixAgeMs = 4100;
            draft.back() = static_cast<char>('a' + step % 26);
            break;
        case Scenario::Picker:
            frame.page = Page::Emoji;
            frame.emojiPage = step / 6 % emoji::pageCount();
            frame.selected = step % emoji::pageAt(frame.emojiPage).count;
            frame.emojiFull = step % 11 == 0;
            break;
        }
        frame.trackReadVisibility = visibility;
        return drawFrame(&display, 0, 0, frame);
    }
};

uint64_t addDigest(uint64_t digest, uint64_t value)
{
    return (digest ^ value) * UINT64_C(1099511628211);
}

uint64_t digestScenario(Scenario scenario)
{
    Fixture fixture(scenario);
    auto digest = UINT64_C(14695981039346656037);
    for (unsigned i = 0; i < 96; ++i) {
        const int maximum = fixture.paint(scenario, i, true);
        digest = addDigest(digest, maximum);
        for (const auto pixel : fixture.display.pixels)
            digest = addDigest(digest, pixel);
        for (const auto &message : fixture.messages) {
            digest = addDigest(digest, message.heightPx);
            digest = addDigest(digest, static_cast<unsigned>(message.unread));
        }
    }
    return digest;
}

uint64_t digestPages()
{
    Fixture fixture(Scenario::Scroll);
    fixture.presets = {u8"On my way 👍", "I'm home"};
    const LocationRows locations{{LocationRow{"Mia", "5 sec ago", "8 m N", false, "N"},
                                  LocationRow{"Alex", "Heard 9 min ago", "190 m NW", true, "NW"}, {}},
                                 {2, 0, 2, true}};
    fixture.frame.locations = &locations;
    fixture.frame.ownLocationFresh = true;
    fixture.frame.home.saved = true;
    fixture.frame.home.hasDistance = true;
    fixture.frame.home.direction = "NE";
    fixture.frame.homeDistance = "49 m NE";
    fixture.frame.location = LocationStatus::Transmitted;
    constexpr std::array pages{Page::Setup, Page::Chat, Page::Reply, Page::Quick, Page::Compose, Page::Confirm,
                               Page::Notifications, Page::FindFamily, Page::ShareLocation, Page::Emoji,
                               Page::Settings, Page::Home, Page::HomeConfirm};
    auto digest = UINT64_C(14695981039346656037);
    for (const bool overlay : {false, true}) {
        fixture.frame.showStockOverlay = overlay;
        for (const auto page : pages) {
            for (int i = 0; i < 3; ++i) {
                fixture.frame.page = page;
                fixture.frame.selected = i;
                fixture.frame.scrollY = 1 + i * 16;
                fixture.frame.followLatest = false;
                fixture.frame.trackReadVisibility = !overlay;
                std::fill(fixture.display.pixels.begin(), fixture.display.pixels.end(), 0xffff);
                digest = addDigest(digest, drawFrame(&fixture.display, 0, 0, fixture.frame));
                for (const auto pixel : fixture.display.pixels)
                    digest = addDigest(digest, pixel);
            }
        }
    }
    return digest;
}

double medianFrameTime(Scenario scenario, unsigned sampleFrames)
{
    Fixture fixture(scenario);
    for (unsigned i = 0; i < 120; ++i)
        fixture.paint(scenario, i);
    std::array<double, 7> samples;
    for (auto &sample : samples) {
        const auto start = std::clock();
        for (unsigned i = 0; i < sampleFrames; ++i)
            fixture.paint(scenario, i);
        sample = (std::clock() - start) * 1e6 / CLOCKS_PER_SEC / sampleFrames;
    }
    std::sort(samples.begin(), samples.end());
    return samples[samples.size() / 2];
}

} // namespace

int main(int argc, char **argv)
{
    const auto frames = argc > 1 ? std::strtoul(argv[1], nullptr, 10) : 1500;
    if (frames == 0)
        return 1;
    std::cout << "scenario median_cpu_us_per_frame pixel_and_state_digest\n";
    for (size_t i = 0; i < scenarios.size(); ++i)
        std::cout << names[i] << ' ' << std::fixed << std::setprecision(2) << medianFrameTime(scenarios[i], frames) << ' '
                  << std::hex << digestScenario(scenarios[i]) << std::dec << '\n';
    std::cout << "all-pages-color-and-mono - " << std::hex << digestPages() << '\n';
}

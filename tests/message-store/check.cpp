#include "MessageStore.h"
#include <cstdio>
#include <random>
#include <utility>

static meshtastic_MeshPacket packet(int id, unsigned channel, const std::string &text, bool dirtyTail = false) {
    meshtastic_MeshPacket p{};
    p.from = id;
    p.to = NODENUM_BROADCAST;
    p.channel = channel;
    auto &payload = p.decoded.payload;
    assert(text.size() <= sizeof(payload.bytes));
    if (dirtyTail)
        memset(payload.bytes, 'z', sizeof(payload.bytes));
    memcpy(payload.bytes, text.data(), text.size());
    payload.size = text.size();
    return p;
}
static std::string labeled(unsigned id, size_t len) {
    auto s = std::to_string(id) + "-";
    s.resize(len, 'a' + id % 26);
    return s;
}
using Expected = std::vector<std::pair<uint32_t, std::string>>;
static void verify(const Expected &expected) {
    const auto &actual = messageStore.getMessages();
    assert(actual.size() == expected.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        assert(actual[i].sender == expected[i].first && MessageStore::getText(actual[i]) == expected[i].second);
        assert(actual[i].textLength == expected[i].second.size());
    }
}
static void checkHistory() {
    messageStore.clearAllMessages();
    Expected expected;
    std::mt19937 rng(895);
    const auto add = [&](unsigned i, size_t length) {
        auto text = labeled(i, length);
        messageStore.addFromPacket(packet(i, i % 3, text, true));
        if (expected.size() == MAX_MESSAGES_SAVED)
            expected.erase(expected.begin());
        expected.emplace_back(i, text);
        verify(expected);
    };
    for (unsigned i = 1; i <= MAX_MESSAGES_SAVED; ++i)
        add(i, 219);
    for (unsigned i = MAX_MESSAGES_SAVED + 1; i < 250; ++i) {
        if (i % 6 == 1 && !expected.empty()) {
            messageStore.deleteOldestMessage();
            expected.erase(expected.begin());
        } else if (i % 7 == 1) {
            messageStore.deleteOldestMessageInChannel(2);
            auto it = std::find_if(expected.begin(), expected.end(), [](const auto &m){ return m.first % 3 == 2; });
            if (it != expected.end())
                expected.erase(it);
        } else if (i % 23 == 1) {
            messageStore.deleteAllMessagesInChannel(1);
            expected.erase(std::remove_if(expected.begin(), expected.end(), [](const auto &m){return m.first % 3 == 1;}), expected.end());
        }
        verify(expected);
        add(i, 1 + rng() % 219);
    }
#if ENABLE_MESSAGE_PERSISTENCE
    messageStore.saveToFlash();
    assert(flashBytes.size() == 1 + expected.size() * 238 && flashBytes.front() == expected.size());
    messageStore.loadFromFlash();
    verify(expected);
    add(250, 219);
    nowMs += 7200 * 1000;
    messageStoreAutosaveTick();
    messageStore.loadFromFlash();
    verify(expected);
    // A legacy record could claim more bytes than the text actually held.
    flashBytes.assign(239, 0);
    flashBytes[0] = 1;
    flashBytes[5] = 23;
    flashBytes[17] = 255;
    flashBytes[18] = 8;
    memcpy(flashBytes.data() + 19, "legacy", 6);
    messageStore.loadFromFlash();
    verify({{23, "legacy"}});
    // Keep only complete records from an interrupted/truncated legacy file.
    flashBytes[0] = 2;
    flashBytes.resize(240);
    messageStore.loadFromFlash();
    verify({{23, "legacy"}});
#endif
    messageStore.clearAllMessages();
    for (unsigned peer : {3U, 4U, 3U, 3U})
        messageStore.addFromString(peer, 0, labeled(peer, 10));
    messageStore.deleteOldestMessageWithPeer(3);
    verify({{4, labeled(4, 10)}, {3, labeled(3, 10)}, {3, labeled(3, 10)}});
    messageStore.deleteAllMessagesWithPeer(3);
    verify({{4, labeled(4, 10)}});
    messageStore.clearAllMessages();
    verify({});
}
static void noPool() {
    messageStore.addFromString(1, 0, "sample");
    verify({{1, ""}});
    messageStore.addFromPacket(packet(2, 1, "next"));
    verify({{1, ""},{2, ""}});
#if ENABLE_MESSAGE_PERSISTENCE
    flashBytes = {0x41, 0x42};
    const auto old = flashBytes;
    messageStore.saveToFlash();
    nowMs += 7200 * 1000;
    messageStoreAutosaveTick();
    assert(flashBytes == old);
#endif
}
static void smallPool() {
    messageStore.clearAllMessages();
    for (unsigned id = 1; id < 150; ++id) {
        auto n = (id % 5 == 0 ? 219 : 10 + id % 40);
        messageStore.addFromPacket(packet(id, id % 2, labeled(id, n), true));
        for (const auto &m : messageStore.getMessages()) {
            auto len = (m.sender % 5 == 0 ? 219 : 10 + m.sender % 40);
            assert(MessageStore::getText(m) == labeled(m.sender, std::min<size_t>(MESSAGE_TEXT_POOL_SIZE - 1, len)));
        }
    }
}
#ifndef MESSAGE_STORE_REFERENCE
static void checkUTF8Boundaries() {
    const size_t cap = std::min<size_t>(MAX_MESSAGE_SIZE, MESSAGE_TEXT_POOL_SIZE) - 1;
    for (const std::string &cp : {std::string("é"), std::string("⌂"), std::string("👍")}) {
        for (size_t included = 0; included <= cp.size(); ++included) {
            const std::string prefix(cap - included, 'x');
            const std::string wire = prefix + cp + "tail";
            const std::string expected = included == cp.size() ? prefix + cp : prefix;
            messageStore.clearAllMessages();
            auto p = packet(1, 0, wire, true);
            messageStore.addFromPacket(p);
            verify({{1, expected}});
            assert(p.decoded.payload.size == wire.size() && !memcmp(p.decoded.payload.bytes, wire.data(), wire.size()));
#if ENABLE_MESSAGE_PERSISTENCE
            messageStore.saveToFlash();
            assert(flashBytes.size() == 239 && flashBytes[17] == expected.size() && flashBytes[18] == 0);
            assert(!memcmp(flashBytes.data() + 19, expected.data(), expected.size()) && flashBytes[19 + expected.size()] == 0);
            messageStore.loadFromFlash();
            verify({{1, expected}});
#endif
        }
    }
    // A record ending in a partial character could be malformed input or an older
    // truncated record. Preserve it when there is no source continuation to exclude.
    for (const std::string &body : {std::string("a\xe2\x82", 3), std::string(cap - 1, 'x') + "\xf0", std::string(cap, 'x')}) {
        messageStore.clearAllMessages();
        StoredMessage m;
        m.sender = 2;
        std::vector<char> exact(body.begin(), body.end()); // No terminator and no readable byte beyond the span.
        messageStore.addLiveMessage(m, exact.data(), exact.size());
        verify({{2, body}});
#if ENABLE_MESSAGE_PERSISTENCE
        messageStore.saveToFlash();
        messageStore.loadFromFlash();
        verify({{2, body}});
#endif
    }
    messageStore.clearAllMessages();
    auto badLength = packet(3, 0, "", true);
    badLength.decoded.payload.size = UINT16_MAX;
    messageStore.addFromPacket(badLength);
    verify({{3, std::string(cap, 'z')}});
}
#endif
int main(int argc, char **) {
    if (std::getenv("PAGER_TEST_NO_POOL")) {
        noPool();
        return 0;
    }
#ifndef MESSAGE_STORE_REFERENCE
    checkUTF8Boundaries();
#endif
    if (MESSAGE_TEXT_POOL_SIZE < MAX_MESSAGES_SAVED * MAX_MESSAGE_SIZE) {
        smallPool();
        return 0;
    }
    const bool reference = argc > 1;
    messageStore.clearAllMessages();
    for (int i = 1; i <= 20; ++i)
        messageStore.addFromPacket(packet(i, i % 2, labeled(i, 219)));
    const auto &first = messageStore.getMessages().front();
    const bool collision = MessageStore::getText(first) != labeled(first.sender, 219);
    messageStore.clearAllMessages();
    const auto &brief = messageStore.addFromPacket(packet(99, 0, "hello", true));
    const bool readPast = brief.textLength != 5;
    messageStore.addFromString(83, 0, std::string(600, 'Y'));
    const auto &typed = messageStore.getMessages().back();
    const bool badTyped = typed.textLength != strlen(MessageStore::getText(typed));
    messageStore.clearAllMessages();
    for (unsigned i = 1; i <= 19; ++i)
        messageStore.addFromPacket(packet(i, i == 11 ? 3 : 1, labeled(i, i == 5 ? 211 : 219)));
    messageStore.deleteAllMessagesInChannel(3);
    for (unsigned i = 20; i <= 21; ++i)
        messageStore.addFromPacket(packet(i, 1, labeled(i, 219)));
    const bool mixed = MessageStore::getText(messageStore.getMessages().front()) != labeled(1, 219);
    messageStore.deleteOldestMessageInChannel(1);
    const bool erasedTooMany = messageStore.getMessages().empty();
    if (reference) {
        std::printf("Oldest overwritten at capacity=%d; after selective delete=%d; packet length ignored=%d; "
                    "wrong typed length=%d; oldest-in-thread removed all=%d\n", collision, mixed, readPast, badTyped, erasedTooMany);
        assert(collision && mixed && readPast && badTyped && erasedTooMany);
        return 0;
    }
    assert(!collision && !mixed && !readPast && !badTyped && !erasedTooMany);
#ifndef MESSAGE_STORE_REFERENCE
    messageStore.clearAllMessages();
    StoredMessage outgoing;
    outgoing.sender = nodeDB->getNodeNum();
    outgoing.dest = 43;
    outgoing.type = MessageType::DM_TO_US;
    outgoing.ackStatus = AckStatus::NONE;
    messageStore.addLiveMessage(outgoing, "short draft", 5);
    verify({{77, "short"}});
    assert(messageStore.getMessages().back().dest == 43 && messageStore.getMessages().back().ackStatus == AckStatus::NONE);
#endif
    messageStore.clearAllMessages();
    messageStore.addFromString(5, 0, std::string("a\0b", 3));
    verify({{5, "a"}});
    messageStore.addFromPacket(packet(6, 0, "", true));
    verify({{5, "a"}, {6, ""}});
    checkHistory();
}

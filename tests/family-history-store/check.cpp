#include "FSCommon.h"
#include "graphics/PagerFamilyChannel.h"
#include "graphics/PagerFamilyHistoryStore.h"
#include <cassert>
#include <iostream>

namespace Store = graphics::PagerFamilyHistoryStore;
bool safePower = true;
bool hasFamily = true;
uint8_t testKeyId = 1;

bool graphics::PagerFamilyChannel::copyHistoryKey(std::array<uint8_t, 32> &key, size_t &length)
{
    if (!hasFamily)
        return false;
    key.fill(testKeyId);
    length = key.size();
    return true;
}

int main()
{
    const Store::Bytes chats{2, 5, 7}, fixes{8, 9, 6};
    Store::Bytes result;
    using Store::Record;
    assert(!Store::load(Record::Messages, result));
    assert(Store::save(Record::Messages, chats));
    assert(Store::save(Record::Locations, fixes));
    assert(Store::load(Record::Messages, result) && result == chats);
    assert(Store::load(Record::Locations, result) && result == fixes);
    const std::string chatPath = "/prefs/family-chat.bin";
    const auto good = FSCom.files.at(chatPath);
    FSCom.files[chatPath] = FSCom.files.at("/prefs/family-fixes.bin");
    assert(!Store::load(Record::Messages, result) && result.empty());
    FSCom.files[chatPath] = good;
    FSCom.files[chatPath][6] ^= 1;
    assert(!Store::load(Record::Messages, result));
    FSCom.files[chatPath] = good;

    testKeyId = 2;
    assert(!Store::load(Record::Messages, result));
    assert(!Store::load(Record::Locations, result));
    testKeyId = 1;
    hasFamily = false;
    assert(!Store::load(Record::Messages, result));
    assert(!Store::save(Record::Messages, fixes));
    hasFamily = true;

    safePower = false;
    assert(!Store::save(Record::Messages, fixes));
    safePower = true;
    shortWrite = true;
    assert(!Store::save(Record::Messages, fixes));
    shortWrite = false;
    failRename = true;
    assert(!Store::save(Record::Messages, fixes));
    failRename = false;
    assert(Store::load(Record::Messages, result) && result == chats);
    assert(!FSCom.files.count("/prefs/family-chat.tmp"));
    assert(!Store::save(Record::Locations, Store::Bytes(1025)));
    assert(!Store::save(Record::Messages, Store::Bytes(12289)));
    assert(Store::save(Record::Messages, Store::Bytes(12288)));
    assert(Store::load(Record::Messages, result) && result.size() == 12288);
    Store::suspendForFactoryReset();
    FSCom.files.clear(); // Factory reset's /prefs removal.
    assert(!Store::save(Record::Messages, chats));
    assert(!Store::save(Record::Locations, fixes));
    assert(!Store::load(Record::Messages, result) && FSCom.files.empty());
    std::cout << "Family history store: key changes, tampering, bounds, interrupted write, atomic replacement and factory reset passed\n";
}

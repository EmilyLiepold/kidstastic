#include "Throttle.h"
#include "meshtastic/deviceonly.pb.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <string>
#include <tuple>

using Row = meshtastic_NodeInfoLite;
using Rows = std::vector<Row>;
static uint32_t ticks = 20, epoch = 20000, clockReads = 0;
static uint32_t millis() { return ticks; }
static uint32_t getTime()
{
    ++clockReads;
    return epoch;
}

class NodeDB
{
  public:
    Rows *meshNodes;
    pb_size_t numMeshNodes;
    bool sortingIsPaused = false;
    uint32_t lastSort = 0;
    uint32_t getNodeNum() { return 7; }
    void sortMeshDB();
    size_t getNumOnlineMeshNodes(bool localOnly);
};

#define LOG_INFO(...) (void)0
#include "node-db.inc"

static Rows nodes(unsigned count)
{
    Rows rows(count);
    for (unsigned i = 0; i < count; ++i) {
        rows[i].num = i + 10;
        rows[i].last_heard = 1000 - i;
        rows[i].bitfield = i;
        rows[i].snr = static_cast<float>(i);
        rows[i].is_favorite = i < count / 9;
    }
    if (!rows.empty())
        rows.front().num = 7;
    return rows;
}

static void checkOrder(Rows rows, pb_size_t active)
{
    const auto key = [](const Row &r) {
        return std::make_tuple(r.num == 7, r.num != 7 && r.is_favorite, r.num == 7 ? 0U : r.last_heard);
    };
    Rows expected(rows);
    std::stable_sort(expected.begin(), expected.begin() + active,
                     [&key](const Row &a, const Row &b) { return key(a) > key(b); });

    NodeDB db{&rows, active};
    db.sortMeshDB();
    for (size_t i = 0; i < rows.size(); ++i) {
        assert(rows[i].bitfield == expected[i].bitfield);
        assert(rows[i].snr == expected[i].snr);
        assert(rows[i].num == expected[i].num);
        assert(rows[i].last_heard == expected[i].last_heard);
        assert(rows[i].is_favorite == expected[i].is_favorite);
    }
}

static void checkThrottling()
{
    Rows rows = nodes(3);
    NodeDB db{&rows, 3};
    ticks = UINT32_MAX - 100;
    db.sortMeshDB();
    std::swap(rows[0], rows[2]);
    ticks += 4999;
    db.sortMeshDB();
    assert(rows[2].num == 7);
    ++ticks;
    db.sortingIsPaused = true;
    db.sortMeshDB();
    assert(rows[2].num == 7);
    db.sortingIsPaused = false;
    db.sortMeshDB();
    assert(rows[0].num == 7);
}

static void checkAge(bool reference)
{
    Rows rows = nodes(8);
    const uint32_t times[] = {epoch, epoch - 1, epoch - 7199, epoch - 7200, epoch - 7201, epoch + 1, 0, epoch};
    for (unsigned i = 0; i < rows.size(); ++i)
        rows[i].last_heard = times[i];
    rows[1].via_mqtt = true;
    NodeDB db{&rows, 7}; // the last row is outside the active prefix
    clockReads = 0;
    assert(db.getNumOnlineMeshNodes(false) == 4);
    assert(clockReads == (reference ? 7U : 1U));
    clockReads = 0;
    assert(db.getNumOnlineMeshNodes(true) == 3);
    assert(clockReads == (reference ? 6U : 1U));
    ++epoch;
    assert(db.getNumOnlineMeshNodes(false) == 3);
    meshtastic_MeshPacket packet{};
    for (auto &row : rows) {
        packet.rx_time = row.last_heard;
        const uint32_t age = epoch >= row.last_heard ? epoch - row.last_heard : 0;
        assert(sinceLastSeen(&row) == age && sinceReceived(&packet) == age);
    }
    epoch = 1;
    for (uint32_t report : {UINT32_MAX, 1U, 2U, 100U}) {
        packet.rx_time = report;
        rows[0].last_heard = report;
        const uint32_t expected = report == UINT32_MAX ? 2 : 0;
        assert(sinceLastSeen(&rows[0]) == expected && sinceReceived(&packet) == expected);
    }
    db.numMeshNodes = 0;
    assert(db.getNumOnlineMeshNodes(false) == 0);

    Rows full = nodes(250);
    db = {&full, static_cast<pb_size_t>(full.size())};
    epoch = 2500;
    clockReads = 0;
    assert(db.getNumOnlineMeshNodes(false) == full.size());
    assert(clockReads == (reference ? full.size() : 1));
}

// The fixture reset is outside the timer; use the median of independent batches.
static void benchmark(const char *name, const Rows &input)
{
    using Clock = std::chrono::steady_clock;
    constexpr size_t batchSize = 24;
    std::vector<std::vector<Row>> batch(batchSize, input);
    std::vector<double> samples;
    unsigned checksum = 0;
    for (unsigned round = 0; round < 15; ++round) {
        for (auto &rows : batch)
            rows = input;
        const auto start = Clock::now();
        for (auto &rows : batch) {
            NodeDB db{&rows, static_cast<pb_size_t>(input.size())};
            db.sortMeshDB();
        }
        const auto elapsed = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        for (const auto &rows : batch)
            for (const auto &row : rows)
                checksum = checksum * 31 + row.bitfield;
        samples.push_back(elapsed / batchSize);
    }
    std::sort(samples.begin(), samples.end());
    std::printf("%24s %8.2f us  %08x\n", name, samples[samples.size() / 2], checksum);
}

int main(int argc, char **argv)
{
    const std::string option = argc > 1 ? argv[1] : "";
    const bool reference = option == "--bench-reference";
    std::mt19937 rng(1986);
    NodeDB empty{nullptr, 0};
    empty.sortMeshDB();
    assert(empty.getNumOnlineMeshNodes(false) == 0);
    checkOrder({}, 0);
    checkOrder(nodes(1), 1);
    for (unsigned i = 0; i < 128; ++i) {
        Rows rows = nodes(250);
        for (auto &row : rows) {
            row.last_heard = rng() % 9;
            row.is_favorite = rng() % 2;
            if (rng() % 31 == 0)
                row.num = 7;
        }
        std::shuffle(rows.begin(), rows.end(), rng);
        checkOrder(rows, i % 2 ? 250 : i);
    }
    checkThrottling();
    checkAge(reference);
    std::puts("NodeDB stable order, throttling, full records, inactive tail, ages and online counts passed");
    if (reference || option == "--bench") {
        Rows rows = nodes(250);
        std::printf("Host sort benchmark, %zu active nodes, %zu bytes per node\n", rows.size(), sizeof(Row));
        benchmark("ordered", rows);
        rows.back().last_heard = 2000;
        benchmark("one distant update", rows);
        std::shuffle(rows.begin(), rows.end(), rng);
        benchmark("shuffled", rows);
        std::sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) { return a.last_heard < b.last_heard; });
        benchmark("oldest first", rows);
    }
}

// Drive the registered GPIO ISR and the pinned ThreadController::runOrDelay.
void checkAwakeKeyInterrupt(Events &raw)
{
    ThreadController controller;
    assert(controller.add(&keyboard));
    display.awake = true;
    const auto ready = keyboard.preparePagerKeyWake();
    assert(ready == PagerKeyWake::Armed);
    keyboard.resumePagerKeyInterrupt(ready);
    auto runNow = [&] {
        assert(keyboard.tillRun(nowMs) <= 0);
        controller.runOrDelay();
    };
    auto periodic = [&] {
        assert(keyboard.tillRun(nowMs) > 0);
        nowMs += keyboard.tillRun(nowMs);
        runNow();
    };
    keyboard.setIntervalFromNow(0);
    runNow();
    // Use the same release offsets with IRQ delivery enabled and suppressed. Model one millisecond
    // from a signaled semaphore to the next cooperative scheduler pass. Periodic fallback uses its own deadline.
    for (unsigned scope : {0u, 1u}) {
        composeScope = scope;
        periodic();
        const long interval = keyboard.tillRun(nowMs);
        for (bool lostEdge : {true, false}) {
            unsigned totalDelay = 0, maxDelay = 0;
            dropAwakeEdge = lostEdge;
            for (unsigned step = 0; step < 10; ++step) {
                const auto offset = 1 + step * (interval / 10);
                nowMs += offset;
                const auto reads = Wire.countReads;
                const auto wakes = concurrency::mainDelay.irqSignals;
                Wire.key(down(a));
                Wire.key(a);
                assert(Wire.countReads == reads && raw.received.empty());
                assert(concurrency::mainDelay.irqSignals == wakes + !lostEdge);
                const long due = keyboard.tillRun(nowMs);
                assert(due == (lostEdge ? interval - offset : 0));
                const unsigned delay = due > 0 ? due : 1;
                nowMs += delay;
                runNow();
                raw.expect(INPUT_BROKER_ANYKEY, 'a');
                totalDelay += delay;
                if (delay > maxDelay)
                    maxDelay = delay;
            }
            std::cout << interval << " ms fallback, " << (lostEdge ? "masked" : "active")
                      << " IRQ: ten releases mean " << totalDelay / 10.0 << " ms, max " << maxDelay << " ms\n";
        }
    }
    composeScope = 0;
    periodic();

    // Electrical edges with no record coalesce and then detach. An idle fallback re-arms without extra bus reads.
    const auto idleReads = Wire.countReads;
    const auto wakes = concurrency::mainDelay.irqSignals;
    const auto interactions = powerFSM.triggers;
    for (unsigned i = 0; i < 100; ++i)
        keyFallingEdge();
    assert(concurrency::mainDelay.irqSignals == wakes + 1 && Wire.countReads == idleReads);
    runNow();
    assert(!keyIsr && Wire.countReads == idleReads + 1 && raw.received.empty() && powerFSM.triggers == interactions);
    keyFallingEdge();
    periodic();
    assert(keyIsr && Wire.countReads == idleReads + 2 && concurrency::mainDelay.irqSignals == wakes + 1);

    Wire.key(down(a));
    Wire.key(a);
    Wire.failEventRead = true;
    runNow();
    assert(!keyIsr && raw.received.empty() && Wire.fifo.size() == 2);
    periodic();
    raw.expect(INPUT_BROKER_ANYKEY, 'a');
    assert(keyIsr);

    // A key arriving during W1C is drained even if the line no longer signals it.
    Wire.keyLatched = true;
    Wire.keyDuringClear = down(a);
    keyFallingEdge();
    runNow();
    Wire.key(a);
    runNow();
    raw.expect(INPUT_BROKER_ANYKEY, 'a');

    // A stuck-low line gets one rescan, even with a controller reporting plausible events in both passes.
    keyboardIntLevel = LOW;
    Wire.key(down(a));
    runNow();
    Wire.key(a);
    runNow();
    raw.expect(INPUT_BROKER_ANYKEY, 'a');
    assert(!keyIsr && keyboard.tillRun(nowMs) == 300);
    periodic();
    assert(!keyIsr && keyboard.tillRun(nowMs) == 300);
    keyboardIntLevel = HIGH;
    periodic();
    assert(keyIsr);

    // Failed preflight keeps periodic service. A genuine subsequent key can recover the verified controller once.
    keyboard.suspendPagerKeyInterrupt();
    keyboard.resumePagerKeyInterrupt(PagerKeyWake::Unavailable);
    Wire.configRegister = 0;
    const auto configWrites = Wire.configWrites;
    periodic();
    assert(!keyIsr && Wire.configWrites == configWrites);
    Wire.key(down(a));
    Wire.key(a);
    keyAtAttachment = down(a);
    periodic();
    raw.expect(INPUT_BROKER_ANYKEY, 'a');
    assert(keyIsr && Wire.configWrites == configWrites + 1 && keyboard.tillRun(nowMs) == 0);
    runNow();
    Wire.key(a);
    runNow();
    raw.expect(INPUT_BROKER_ANYKEY, 'a');

#ifdef PAGER_FAMILY_UI
    Wire.key(down(enter));
    assert(keyboard.capturePendingPagerKeys());
    const auto painted = PagerSelectPress::latest();
    Wire.key(enter);
    runNow();
    assert(raw.received.size() == 1 && raw.received.front().physicalPressId == painted);
    raw.expect(INPUT_BROKER_SELECT, 0);
    Wire.key(down(enter));
    Wire.key(enter);
    runNow();
    assert(raw.received.size() == 1 && PagerSelectPress::isAfter(raw.received.front().physicalPressId, painted));
    raw.expect(INPUT_BROKER_SELECT, 0);
#endif
}

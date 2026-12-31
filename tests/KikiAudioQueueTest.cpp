// license:GPLv3+
#include "KikiAudioQueue.h"
#include <cassert>

using namespace std::chrono_literals;

static auto block(uint64_t generation, uint8_t value)
{
    auto p = std::make_unique<Kiki::AudioChunk>();
    p->sampleRate = 44100;
    p->channels = 2;
    p->floatSamples = true;
    p->generation = generation;
    p->samples.assign(441 * 8, value);
    return p;
}

int main()
{
    Kiki::AudioQueue queue;
    Kiki::AudioQueue::Clock::time_point t{};
    assert(queue.Push(block(1, 1), t));
    assert(!queue.Push(block(1, 2), t + 10ms));
    auto both = queue.Take(t + 16ms);
    assert(both && both->samples.size() == 882 * 8);
    assert(both->samples.front() == 1 && both->samples.back() == 2);
    assert(!queue.Take(t + 17ms));

    // Eight seconds with no main-thread dispatch. Only one callback is
    // scheduled and it can only publish the most recent 100 ms.
    int scheduled = 0;
    for (int i = 0; i < 800; ++i)
        scheduled += queue.Push(block(1, uint8_t(i)), t + i * 10ms);
    assert(scheduled == 1);
    auto live = queue.Take(t + 7999ms);
    assert(live && live->samples.size() <= 4410 * 8);
    assert(live->samples.front() == uint8_t(790) && live->samples.back() == uint8_t(799));
    assert(queue.Push(block(1, 3), t + 8s));
    assert(!queue.Take(t + 9s)); // producer stopped too
    assert(queue.Push(block(1, 4), t + 10s));
    assert(!queue.Push(block(2, 5), t + 10s));
    auto reset = queue.Take(t + 10s);
    assert(reset->generation == 2 && reset->samples.size() == 441 * 8 && reset->samples.front() == 5);
    for (int i = 0; i < 11; ++i) queue.Push(block(2, uint8_t(i)), t + 11s);
    assert(queue.Take(t + 11s)->samples.front() == 10); // catch-up burst
}

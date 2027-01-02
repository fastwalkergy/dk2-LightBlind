#include <cassert>
#include <cmath>
#include <cstdio>

#include "gameplay/blind/util/LightHitTracker.h"

using namespace blind::util;

namespace {

bool Near(float a, float b)
{
    return std::fabs(a - b) < 1e-5f;
}

} // namespace

int main()
{
    LightHit hits[kLightHitSlots] = {};
    assert(RecordLightHit(hits, kLightHitSlots, 1, 100) == 1);
    assert(RecordLightHit(hits, kLightHitSlots, 2, 100) == 2);
    assert(RecordLightHit(hits, kLightHitSlots, 1, 100) == 2);
    assert(RecordLightHit(hits, kLightHitSlots, 1, 101) == 2);
    assert(RecordLightHit(hits, kLightHitSlots, 1, 101) == 2);

    ClearLightHits(hits);
    assert(RecordLightHit(hits, kLightHitSlots, 1, 100) == 1);
    assert(RecordLightHit(hits, kLightHitSlots, 2, 101) == 2);
    assert(RecordLightHit(hits, kLightHitSlots, 3, 102) == 2);

    ClearLightHits(hits);
    assert(RecordLightHit(hits, kLightHitSlots, 1, 100) == 1);
    assert(RecordLightHit(hits, kLightHitSlots, 2, 102) == 1);
    assert(RecordLightHit(hits, kLightHitSlots, 3, 105) == 1);

    ClearLightHits(hits);
    assert(RecordLightHit(hits, kLightHitSlots, 1, 1000) == 1);
    ClearLightHits(hits);
    assert(RecordLightHit(hits, kLightHitSlots, 2, 500) == 1);
    assert(RecordLightHit(hits, kLightHitSlots, 3, 1000) == 1);

    ClearLightHits(hits);
    for (uint32_t id = 1; id <= 5; ++id) {
        assert(RecordLightHit(hits, kLightHitSlots, id, 2000) == (id < 4 ? static_cast<int>(id) : 4));
    }
    int distinct = 0;
    for (const LightHit& hit : hits) {
        if (hit.trooperId != 0) {
            ++distinct;
        }
    }
    assert(distinct == 4);

    assert(Near(LightStackMultiplier(1, 50.0f, 1.0f, false), 1.0f));
    assert(Near(LightStackMultiplier(2, 50.0f, 1.0f, false), 1.5f));
    assert(Near(LightStackMultiplier(3, 50.0f, 1.0f, false), 2.0f));
    assert(Near(LightStackMultiplier(4, 50.0f, 1.0f, false), 2.5f));
    assert(Near(LightStackMultiplier(4, 100.0f, 1.0f, false), 3.0f));
    assert(Near(LightStackMultiplier(3, 50.0f, 1.25f, false), 2.5f));
    assert(Near(LightStackMultiplier(3, 50.0f, 1.25f, true), 1.25f));
    assert(Near(LightStackMultiplier(1, 50.0f, 1.25f, true), 1.25f));

    std::puts("light hit tracker tests passed");
    return 0;
}

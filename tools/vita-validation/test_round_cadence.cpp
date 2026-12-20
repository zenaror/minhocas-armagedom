#include "round_cadence.h"
#include <cassert>

int main()
{
    VitaRoundCadence cadence;
    auto window = cadence.report(100);
    assert(window.duration_us == 0 && window.frames == 0);
    cadence.begin(120);
    cadence.confirmed(150, false, true, true);
    cadence.confirmed(230, false, true, true);
    window = cadence.report(250);
    assert(window.duration_us == 130 && window.frames == 2 && window.peak_us == 80);
    assert(window.p8_frames == 2 && window.queued_frames == 2);

    cadence.confirmed(400, false, true, true);
    cadence.confirmed(500, true, true, false);
    cadence.finish(530, true);
    window = cadence.report(600);
    assert(window.duration_us == 280 && window.frames == 2 && window.peak_us == 170);
    assert(window.paused_frames == 1 && window.p8_frames == 2 && window.queued_frames == 1);
    assert(cadence.begin_us == 120 && cadence.end_us == 530 && cadence.tail_us == 30);
    assert(cadence.natural && !cadence.active && cadence.generation == 1);
    window = cadence.report(700);
    assert(window.duration_us == 0 && window.frames == 0);

    cadence.begin(720);
    cadence.confirmed(750, false, true, true);
    cadence.finish(800, false);
    cadence.begin(860);
    cadence.confirmed(900, false, true, true);
    window = cadence.report(1000);
    assert(window.duration_us == 220 && window.frames == 2 && cadence.generation == 3);
    assert(cadence.active && !cadence.natural);
}

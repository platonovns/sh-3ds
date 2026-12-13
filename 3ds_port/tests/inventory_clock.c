#include <assert.h>
#include <stdio.h>
#include "inventory_clock.h"

static void cadence(unsigned fps)
{
    unsigned phase, last = 0, flips = 0, ticks = 0;
    int timer = 0;
    assert(inventory_ticks(&phase, 4096, 0) == 1);
    for (unsigned i = 1; i <= 4 * fps; ++i)
    {
        unsigned now = (4096 * i + fps / 2) / fps;
        int n = inventory_ticks(&phase, now - last, 1);
        assert(n >= 0 && n <= 3);
        last = now;
        ticks += n;
        timer = inventory_scroll(timer, n);
        if (timer == 8)
        {
            timer = 0;
            ++flips;
            if (flips == 1)
                assert(now >= 500 && now <= 548 + 4096 / fps);
        }
    }
    assert(ticks == 240);
    if (fps == 30 || fps == 60)
        assert(flips == 30);
}

int main(void)
{
    for (unsigned hz = 20; hz <= 60; ++hz)
        cadence(hz);
    unsigned phase = 0;
    assert(inventory_ticks(&phase, -123, 1) == 0);
    assert(inventory_ticks(&phase, 4096, 1) == 3);
    assert(inventory_scroll(7, 3) == 8);
    assert(inventory_ticks(&phase, 4096, 0) == 1 && phase == 2048);
    puts("PASS inventory clock 20..60 Hz, bounded stalls and commit at eight");
}

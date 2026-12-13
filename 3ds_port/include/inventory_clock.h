#ifndef SH_3DS_INVENTORY_CLOCK_H
#define SH_3DS_INVENTORY_CLOCK_H

extern int game3ds_inventory_steps;

// The carousel and selection border were authored as eight UI ticks.
// Accumulate fractional ticks without polling input or advancing game logic
// twice. Ignore loading/fade time and bound jumps after a long SD read.
static inline int inventory_ticks(unsigned *phase, int raw_q12, int active)
{
    if (!active)
    {
        *phase = 2048;
        return 1;
    }
    if (raw_q12 <= 0)
        return 0;
    if (raw_q12 >= 205)
        return 3;
    unsigned sum = *phase + (unsigned)raw_q12 * 60;
    *phase = sum & 4095;
    return sum >> 12;
}

static inline int inventory_scroll(int timer, int ticks)
{
    // Do not skip the equality that commits the selection.
    return timer + ticks < 8 ? timer + ticks : 8;
}
#endif

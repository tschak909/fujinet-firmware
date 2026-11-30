// Worst-case read timing at J1, from datasheet limits and core1's cycle counts, for
// the stock 0.98 MHz 6502 and the 1.97 MHz speed-up (a 6502A).
//
// The CPU's side: the address is out tADS after Phi2 falls; data must be on the
// pins tDSU before Phi2 falls again. The card decodes in Phi1, checks the address
// again as Phi2 rises and drives at once; then the NAND gate, the 74LVC245, and
// DD turning the 600's 8T28s inward, whose delay the data then also crosses.
// core1 runs a chore only in Phi2 of a cycle that isn't the card's.
#include "check.h"

typedef struct {
    const char *name;
    int cycle_ns;
    int adr_setup;  /* tADS: Phi2 fall to address valid, max */
    int data_setup; /* tDSU: data valid before Phi2 falls, min */
} cpu_t;

static const cpu_t cpus[] = {
    {"6502 0.983 MHz (stock)", 1017, 300, 100},
    {"6502A 1.966 MHz (speed-up)", 508, 150, 50},
};

#define LVC_IN_NS  7
#define GATE_NS    5
#define LVC245_NS  7
#define LVC07_NS   5
#define T28_TURN_NS 30 /* 8T28 direction change */
#define T28_NS     25

#define CORE1_MHZ 200
#define SYNC_CYCLES 2
#define CHORE_CYCLES 50  /* the longest chore */
#define CHORE_AT 10      /* Phi2 rise to a chore's start: seen, and not the card's */
#define DECODE_CYCLES 20 /* a full decode */
#define DRIVE_CYCLES 8   /* sample, compare the address, data and DRIVE out */

static int cycles_ns(int cycles)
{
    return cycles * 1000 / CORE1_MHZ;
}

static int max_ns(int one, int two)
{
    return one > two ? one : two;
}

// When the byte is at the CPU, from Phi2's fall at the cycle's start.
static int data_at_ns(const cpu_t *cpu, int chore_cycles)
{
    int phi2_rise = cpu->cycle_ns / 2;
    int chore_end = phi2_rise + cycles_ns(CHORE_AT + chore_cycles) - cpu->cycle_ns;
    int decode_from = max_ns(cpu->adr_setup + LVC_IN_NS + cycles_ns(SYNC_CYCLES), chore_end);
    int decoded = decode_from + cycles_ns(DECODE_CYCLES);
    int driven = max_ns(phi2_rise + LVC_IN_NS + cycles_ns(SYNC_CYCLES + DRIVE_CYCLES), decoded);
    int buffers = max_ns(GATE_NS + LVC245_NS, GATE_NS + LVC07_NS + T28_TURN_NS);
    return driven + buffers + T28_NS;
}

static int deadline_ns(const cpu_t *cpu)
{
    return cpu->cycle_ns - cpu->data_setup;
}

int main(void)
{
    for (unsigned idx = 0; idx < sizeof(cpus) / sizeof(cpus[0]); idx++)
    {
        const cpu_t *cpu = &cpus[idx];
        printf("%-28s deadline %4d ns, data worst %4d, typical %4d\n", cpu->name,
               deadline_ns(cpu), data_at_ns(cpu, CHORE_CYCLES), data_at_ns(cpu, 0));
    }
    // The stock machine is met with room to spare, the speed-up with a 6502A too.
    CHECK(data_at_ns(&cpus[0], CHORE_CYCLES) + 200 <= deadline_ns(&cpus[0]));
    CHECK(data_at_ns(&cpus[1], CHORE_CYCLES) <= deadline_ns(&cpus[1]));
    // The previous cycle's chore is over before the address settles, so it costs nothing.
    CHECK(data_at_ns(&cpus[1], CHORE_CYCLES) == data_at_ns(&cpus[1], 0));
    return check_done("test_timing");
}

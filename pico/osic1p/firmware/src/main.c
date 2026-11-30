// main.c -- the FujiNet Challenger 1P card's RP2354B: core1 answers bus cycles,
// core0 runs USB, the disk engine and the link to the ESP32-S3. The card's
// behavior is c1p_card.h and friends, the same C the MAME device and the host
// tests run.
#include <string.h>

#include "hardware/flash.h"
#include "hardware/gpio.h"
#include "hardware/structs/sio.h"
#include "hardware/sync.h"
#include "hardware/timer.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "tusb.h"

#include "c1p_card.h"
#include "fuji_clock.h"

#define PHI2      (1u << C1P_PIN_PHI2)
#define READ      (1u << C1P_PIN_RW)
#define ADDR_MASK (0xFFFFu << C1P_PIN_A0)
#define DATA_MASK (0xFFu << C1P_PIN_D0)

// No Phi2 edge for this long is a C1P switched off.
#define BUS_DEAD_US 300000

// The saved settings: the flash's last sector, past anything the firmware uses.
#define SETTINGS_OFF   (PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE)
#define SETTINGS_MAGIC 0x31533143u /* "C1S1" */

typedef struct {
    uint32_t magic;
    c1p_settings_t settings;
    uint8_t check; /* ~(enabled ^ prefs) */
} saved_t;

c1p_card_t card;
static uint32_t power_ons; /* atomic: core1 counts the C1P coming on */

static inline uint32_t now_us(void)
{
    return timer_hw->timerawl;
}

/* ---- core1: the bus ---- */

// Puts val on the bus for the rest of this read: the '245 turns toward the bus
// first, and its OE and DD drop with Phi2 whatever core1 is doing.
static inline void drive(uint8_t val)
{
    sio_hw->gpio_set = 1u << C1P_PIN_DRIVE;
    sio_hw->gpio_clr = DATA_MASK & ~((uint32_t)val << C1P_PIN_D0);
    sio_hw->gpio_set = (uint32_t)val << C1P_PIN_D0;
    sio_hw->gpio_oe_set = DATA_MASK;
}

static inline void release(void)
{
    sio_hw->gpio_oe_clr = DATA_MASK;
    sio_hw->gpio_clr = 1u << C1P_PIN_DRIVE;
}

// False if Phi2 stayed high past BUS_DEAD_US: the C1P lost power mid-cycle.
static inline bool wait_phi1(void)
{
    uint32_t start = now_us();
    while (sio_hw->gpio_in & PHI2)
        if (now_us() - start > BUS_DEAD_US)
            return false;
    return true;
}

// The last sample taken while Phi2 was high: the CPU's data is stable then.
static inline uint32_t write_sample(uint32_t first)
{
    uint32_t sample = first, cur, start = now_us();
    while (((cur = sio_hw->gpio_in) & PHI2) && now_us() - start <= BUS_DEAD_US)
        sample = cur;
    return sample;
}

static inline bool claims_write(uint16_t addr)
{
    return c1p_ram_bit(addr) || (addr & 0xFF00) == C1P_IO_PAGE ||
           (addr & 0xFFFC) == C1P_PIPE_BASE;
}

// Every cycle is a bus cycle on a 6502. In Phi1 core1 decodes the address as it
// settles; as Phi2 rises it drives a read it answers, or runs one short chore. J1
// has no RESET, so the reset vector's fetch stands for it.
static void __not_in_flash_func(c1p_core1_main)(void)
{
    bool dead = true;
    uint32_t last_cycle = now_us();
    uint32_t key = 0xFFFFFFFFu; /* address and R/W of the last decode */
    bool ours = false;
    uint8_t val = 0;
    uint16_t prev_addr = 0;

    for (;;)
    {
        uint32_t pins = sio_hw->gpio_in;
        if (!(pins & PHI2))
        {
            uint32_t now_key = pins & (ADDR_MASK | READ);
            uint32_t now = now_us();
            if (now_key != key)
            {
                key = now_key;
                ours = (pins & READ) && c1p_peek(&card, (uint16_t)(pins >> C1P_PIN_A0), now, &val);
            }
            if (now - last_cycle > BUS_DEAD_US)
                dead = true;
            continue;
        }
        // Phi2 counts on its second high sample, so a glitch is never a cycle.
        pins = sio_hw->gpio_in;
        if (!(pins & PHI2))
            continue;
        uint16_t addr = (uint16_t)(pins >> C1P_PIN_A0);
        if (dead)
        {
            // Not served: power is coming up, and the CPU is in its reset anyway.
            if (wait_phi1())
            {
                dead = false;
                __atomic_fetch_add(&power_ons, 1, __ATOMIC_RELEASE);
            }
            last_cycle = now_us();
            continue;
        }
        bool alive = true;
        if (pins & READ)
        {
            if ((pins & (ADDR_MASK | READ)) != key)
            {
                key = pins & (ADDR_MASK | READ);
                ours = c1p_peek(&card, addr, now_us(), &val);
            }
            if (ours)
            {
                drive(val);
                alive = wait_phi1();
                release();
                c1p_after_read(&card, addr);
                key = 0xFFFFFFFFu; // the same address next cycle is read afresh
            }
            else
            {
                c1p_bus_idle(&card, now_us());
                alive = wait_phi1();
                if (addr == C1P_VECTOR_LO + 1 && prev_addr == C1P_VECTOR_LO)
                    c1p_bus_reset(&card, now_us());
            }
        }
        else if (claims_write(addr))
        {
            uint32_t sample = write_sample(pins);
            c1p_write(&card, addr, (uint8_t)(sample >> C1P_PIN_D0), now_us());
            alive = !(sio_hw->gpio_in & PHI2);
        }
        else
        {
            c1p_bus_idle(&card, now_us());
            alive = wait_phi1();
        }
        prev_addr = addr;
        if (!alive)
            dead = true;
        last_cycle = now_us();
    }
}

/* ---- core0: USB CDC to the ESP32-S3 ---- */

static size_t usb_tx(void *ctx, const uint8_t *buf, size_t len)
{
    (void)ctx;
    size_t off = 0;
    while (off < len)
    {
        if (!tud_cdc_connected())
            return 0;
        uint32_t wrote = tud_cdc_write(buf + off, (uint32_t)(len - off));
        tud_cdc_write_flush();
        off += wrote;
        if (wrote == 0)
            tud_task();
    }
    return off;
}

static void bus_pins_init(void)
{
    // Inputs carry no pulls: RP2350 pads reset with pull-downs on, and erratum
    // RP2350-E9 makes a pulled-down input latch near 2 V.
    for (uint pin = C1P_PIN_A0; pin <= C1P_PIN_PHI2; pin++)
    {
        gpio_init(pin);
        gpio_disable_pulls(pin);
    }
    for (uint pin = C1P_PIN_DIP0; pin < C1P_PIN_DIP0 + 2; pin++)
    {
        gpio_init(pin);
        gpio_disable_pulls(pin);
    }
    const uint outs[] = {C1P_PIN_DRIVE, C1P_PIN_IRQ, C1P_PIN_NMI, C1P_PIN_LED};
    for (unsigned idx = 0; idx < sizeof(outs) / sizeof(outs[0]); idx++)
    {
        gpio_init(outs[idx]);
        gpio_set_dir(outs[idx], GPIO_OUT);
    }
    gpio_put(C1P_PIN_DRIVE, 0);
    gpio_put(C1P_PIN_IRQ, 1); // into a 74LVC07: high leaves the line to its pull-up
    gpio_put(C1P_PIN_NMI, 1);
    gpio_put(C1P_PIN_LED, 0);
    // The data pins are inputs until a read of ours, with their output latches ready.
    gpio_set_dir_masked(DATA_MASK, 0);
}

static c1p_settings_t load_settings(void)
{
    saved_t saved;
    memcpy(&saved, (const void *)(XIP_BASE + SETTINGS_OFF), sizeof(saved));
    if (saved.magic == SETTINGS_MAGIC &&
        saved.check == (uint8_t)~(saved.settings.enabled ^ saved.settings.prefs))
        return saved.settings;
    c1p_settings_t defaults = {C1P_SET_ALL, 0};
    return defaults;
}

// core1 runs from SRAM and never touches flash, so it keeps serving the bus.
static void store_settings(const c1p_settings_t *settings)
{
    static uint8_t page[FLASH_PAGE_SIZE];
    saved_t saved = {SETTINGS_MAGIC, *settings, (uint8_t)~(settings->enabled ^ settings->prefs)};
    memset(page, 0xFF, sizeof(page));
    memcpy(page, &saved, sizeof(saved));
    uint32_t irq = save_and_disable_interrupts();
    flash_range_erase(SETTINGS_OFF, FLASH_SECTOR_SIZE);
    flash_range_program(SETTINGS_OFF, page, sizeof(page));
    restore_interrupts(irq);
}

// A closed DIP switch reads low and turns its function off, whatever is saved.
static uint8_t forced_off(void)
{
    uint8_t off = 0;
    if (!gpio_get(C1P_PIN_DIP0))
        off |= C1P_SET_RAM;
    if (!gpio_get(C1P_PIN_DIP0 + 1))
        off |= C1P_SET_FLOPPY;
    return off;
}

int main(void)
{
    fuji_clock_init();
    bus_pins_init();

    c1p_settings_t settings = load_settings();
    c1p_card_init(&card, &settings, forced_off(), usb_tx, NULL, now_us());
    multicore_launch_core1(c1p_core1_main);

    tusb_init();
    uint8_t buf[256];
    uint32_t power_ons_seen = 0;
    for (;;)
    {
        uint32_t ons = __atomic_load_n(&power_ons, __ATOMIC_ACQUIRE);
        if (ons != power_ons_seen)
        {
            power_ons_seen = ons;
            c1p_card_power_on(&card);
        }
        if (c1p_card_take_save(&card))
        {
            c1p_settings_t keep = {card.saved, card.settings.prefs};
            store_settings(&keep);
        }
        tud_task();
        uint32_t now = now_us();
        fuji_iolink_set_up(&card.link, tud_cdc_connected(), now);
        while (tud_cdc_available())
        {
            uint32_t len = tud_cdc_read(buf, sizeof(buf));
            fuji_iolink_rx(&card.link, buf, len, now);
        }
        c1p_card_service(&card, now);
        gpio_put(C1P_PIN_LED, card.link.state != FUJI_LS_IDLE);
    }
}

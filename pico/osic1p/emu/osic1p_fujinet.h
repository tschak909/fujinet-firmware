// license:BSD-3-Clause
/* osic1p_fujinet.h -- the FujiNet Challenger 1P card in MAME: the card's own bus
 * side and core0 code (pico/osic1p/firmware), linked over TCP to a fujinet-pc's
 * BoIP port in place of the USB link to the ESP32-S3.
 *
 * $FUJINET_TCP is host:port (default 127.0.0.1:1960); $FUJINET_ASYNC=1 lets
 * emulated time run on while the link waits, instead of stalling it, and
 * $FUJINET_POWER_CONFIG=1 puts CONFIG back in slot 1 at every power-on, as the
 * card does. The configuration switches stand for its DIPs; the settings CONTROL
 * saves are the device's NVRAM.
 */
#ifndef MAME_OSI_OSIC1P_FUJINET_H
#define MAME_OSI_OSIC1P_FUJINET_H

#pragma once

#include <memory>

class osic1p_fujinet_device : public device_t, public device_nvram_interface
{
public:
    osic1p_fujinet_device(const machine_config &mconfig, const char *tag, device_t *owner,
                          u32 clock = 0);
    ~osic1p_fujinet_device();

    // $2000-$7FFF
    u8 ram_r(offs_t offset);
    void ram_w(offs_t offset, u8 data);
    // $C000-$C0FF and $C200-$C203
    u8 io_r(offs_t offset);
    void io_w(offs_t offset, u8 data);
    u8 pipe_r(offs_t offset);
    void pipe_w(offs_t offset, u8 data);
    // the CPU fetched its reset vector: J1 has no RESET line
    void reset_vector();

protected:
    void device_start() override ATTR_COLD;
    void device_reset() override ATTR_COLD;
    void device_stop() override ATTR_COLD;
    ioport_constructor device_input_ports() const override ATTR_COLD;

    void nvram_default() override;
    bool nvram_read(util::read_stream &file) override;
    bool nvram_write(util::write_stream &file) override;

private:
    TIMER_CALLBACK_MEMBER(service);

    u32 now_us();
    u8 forced_off();
    u8 read(u16 addr);
    void link_connect();
    void link_receive();
    static size_t link_send(void *ctx, const u8 *buf, size_t len);

    required_ioport m_switches;
    emu_timer *m_timer;
    struct state;
    std::unique_ptr<state> m_state;
};

DECLARE_DEVICE_TYPE(OSIC1P_FUJINET, osic1p_fujinet_device)

#endif // MAME_OSI_OSIC1P_FUJINET_H

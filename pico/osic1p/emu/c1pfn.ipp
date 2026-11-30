// license:BSD-3-Clause
/* c1pfn.ipp -- a Challenger 1P with the FujiNet card on J1 in place of a Model 610:
 * the card answers $2000-$7FFF, $C000-$C0FF and its pipe at $C200, and watches
 * for the reset vector's fetch. Included at the end of osi.cpp by
 * pico/osic1p/emu/apply.sh, for the driver's input ports and ROMs. */

#include "osic1p_fujinet.h"

namespace {

class c1pfn_state : public c1p_state
{
public:
    c1pfn_state(const machine_config &mconfig, device_type type, const char *tag)
        : c1p_state(mconfig, type, tag), m_card(*this, "fujinet"), m_clock(*this, "CLOCK")
    {
    }

    void c1pfn(machine_config &config) ATTR_COLD;

protected:
    void machine_start() override ATTR_COLD;
    void machine_reset() override ATTR_COLD;

private:
    void fn_mem(address_map &map) ATTR_COLD;

    required_device<osic1p_fujinet_device> m_card;
    required_ioport m_clock;
    memory_passthrough_handler m_vector_tap;
    bool m_vector_low = false;
};

void c1pfn_state::fn_mem(address_map &map)
{
    map.unmap_value_high();
    map(0x0000, 0x1fff).bankrw("bank1");
    map(0x2000, 0x7fff).rw(m_card, FUNC(osic1p_fujinet_device::ram_r),
                           FUNC(osic1p_fujinet_device::ram_w));
    map(0xa000, 0xbfff).rom();
    map(0xc000, 0xc0ff).rw(m_card, FUNC(osic1p_fujinet_device::io_r),
                           FUNC(osic1p_fujinet_device::io_w));
    map(0xc200, 0xc203).rw(m_card, FUNC(osic1p_fujinet_device::pipe_r),
                           FUNC(osic1p_fujinet_device::pipe_w));
    map(0xc704, 0xc707).rw("pia_1", FUNC(pia6821_device::read), FUNC(pia6821_device::write));
    map(0xc708, 0xc70b).rw("pia_2", FUNC(pia6821_device::read), FUNC(pia6821_device::write));
    map(0xc70c, 0xc70f).rw("pia_3", FUNC(pia6821_device::read), FUNC(pia6821_device::write));
    map(0xd000, 0xd3ff).ram().share("video_ram");
    map(0xd400, 0xd7ff).ram().share("color_ram");
    map(0xd800, 0xd800).w(FUNC(c1pfn_state::ctrl_w));
    map(0xdf00, 0xdf00).rw(FUNC(c1pfn_state::keyboard_r), FUNC(c1pfn_state::keyboard_w));
    map(0xf000, 0xf001).rw(m_acia, FUNC(acia6850_device::read), FUNC(acia6850_device::write));
    map(0xf7c0, 0xf7c0).w(FUNC(c1pfn_state::osi630_sound_w));
    map(0xf7e0, 0xf7e0).w(FUNC(c1pfn_state::osi630_ctrl_w));
    map(0xf800, 0xffff).rom();
}

// c1p_state maps its RAM bank at run time, over $2000-$4FFF: the 600 board's own
// 4K or 8K goes back, and the card's handlers are installed again above it.
void c1pfn_state::machine_start()
{
    c1p_state::machine_start();
    address_space &program = m_maincpu->space(AS_PROGRAM);
    u32 onboard = m_ram->size() >= 8 * 1024 ? 0x2000 : 0x1000;
    program.unmap_readwrite(0x0000, 0x4fff);
    program.install_readwrite_bank(0x0000, onboard - 1, membank("bank1"));
    program.install_readwrite_handler(0x2000, 0x7fff,
        read8sm_delegate(*m_card, FUNC(osic1p_fujinet_device::ram_r)),
        write8sm_delegate(*m_card, FUNC(osic1p_fujinet_device::ram_w)));
    // J1 has no RESET: the card sees the CPU fetch $FFFC then $FFFD.
    m_vector_tap = program.install_read_tap(0xfffc, 0xfffd, "fujinet_vector",
        [this](offs_t offset, u8 &data, u8 mem_mask) {
            if (machine().side_effects_disabled())
                return;
            if (offset == 0xfffd && m_vector_low)
                m_card->reset_vector();
            m_vector_low = offset == 0xfffc;
        }, &m_vector_tap);
}

// The clock switch stands for the 1.97 MHz speed-up some C1Ps carry.
void c1pfn_state::machine_reset()
{
    c1p_state::machine_reset();
    m_maincpu->set_unscaled_clock(m_clock->read() ? X1 / 2 : X1 / 4);
}

void c1pfn_state::c1pfn(machine_config &config)
{
    c1p(config);
    m_maincpu->set_addrmap(AS_PROGRAM, &c1pfn_state::fn_mem);
    OSIC1P_FUJINET(config, m_card);
    // The 600 board's 4K or 8K; the card brings the rest.
    m_ram->set_default_size("8K");
    m_ram->set_extra_options("4K");
}

INPUT_PORTS_START(c1pfn)
    PORT_INCLUDE(osi600)
    PORT_START("CLOCK")
    PORT_CONFNAME(0x01, 0x00, "CPU clock")
    PORT_CONFSETTING(0x00, "0.98 MHz")
    PORT_CONFSETTING(0x01, "1.97 MHz")
INPUT_PORTS_END

#define rom_c1pfn rom_sb2m600b

} // anonymous namespace

//    YEAR  NAME   PARENT    COMPAT  MACHINE  INPUT  CLASS        INIT      COMPANY    FULLNAME                                  FLAGS
COMP( 2026, c1pfn, sb2m600b, 0,      c1pfn,   c1pfn, c1pfn_state, init_c1p, "FujiNet", "Challenger 1P with the FujiNet card", MACHINE_SUPPORTS_SAVE )

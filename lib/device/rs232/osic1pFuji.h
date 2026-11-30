#ifdef BUILD_RS232
#ifndef OSIC1PFUJI_H
#define OSIC1PFUJI_H

#include "rs232Fuji.h"

// The Challenger 1P card. Its CONFIG boots from slot 1 as a .65d disk, which
// the card's 610 floppy serves to the ROM's D boot like any other.
class osic1pFuji : public rs232Fuji
{
public:
    std::string config_image() override { return "/autorun.65d"; }
};

#endif /* OSIC1PFUJI_H */
#endif /* BUILD_RS232 */

#!/usr/bin/env bash
# build-cart.sh -- build the RP2354B Challenger 1P card firmware: [--baked | --bake] [board],
# as pico/common/scripts/build-cart.lib.sh describes. Nothing is baked: CONFIG boots from
# slot 1 as a disk image.
CART_BOARD=fujiosic1p_rp2354b
CART_ELF=fujiosic1p
CART_BAKE=""

cart_gen() {
    :
}

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"

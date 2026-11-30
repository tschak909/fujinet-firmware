# The card's bus side and its core0 engine against fake_esp.h: the ROM's disk boot,
# OS-65D's reads and writes on the 610, the address map, the settings and the pipe.
CORE = $(SRC)/c1p_card.c $(SRC)/c1p_disk.c \
       $(COMMON)/src/fujibus.c $(COMMON)/src/fuji_iolink.c $(COMMON)/src/fuji_tcache.c
TESTS = test_rom_boot test_disk test_card test_timing
$(foreach t,$(TESTS),$(eval $(t)_SRCS = $$(CORE)))

include ../../../common/host_test/cart.mk

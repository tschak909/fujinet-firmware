// See c1p_card.h.
#include "c1p_card.h"

#include <string.h>

// FLUSH or INFO: either way a stream in progress ends.
static void host_mark(void *ctx, uint16_t mark)
{
    c1p_card_t *card = (c1p_card_t *)ctx;
    card->info_left = mark == C1P_MARK_INFO ? C1P_INFO_LEN : 0;
}

static void host_stream(void *ctx, ring8_t *to_host)
{
    c1p_card_t *card = (c1p_card_t *)ctx;
    uint8_t info[C1P_INFO_LEN] = {'C', '1', card->saved, card->forced_off,
                                  card->settings.enabled, card->settings.prefs};
    while (card->info_left && ring8_put(to_host, info[C1P_INFO_LEN - card->info_left]))
        card->info_left--;
}

static const fuji_iolink_ops_t c1p_link_ops = {NULL, host_mark, host_stream};

// Only .65d images: one side of nine 256-byte blocks a track.
bool fuji_tcache_accept(const fuji_percom_t *percom, uint16_t *tracks, uint8_t *spt)
{
    if (percom->size != C1P_BLOCK || percom->sides != 1 || percom->cylinders == 0 ||
        percom->cylinders > C1P_MAX_CYL || percom->spt != C1P_BLOCKS)
        return false;
    *tracks = percom->cylinders;
    *spt = C1P_BLOCKS;
    return true;
}

void c1p_card_init(c1p_card_t *card, const c1p_settings_t *settings, uint8_t forced_off,
                   fuji_tx_fn send, void *send_ctx, uint32_t now)
{
    memset(card, 0, sizeof(*card));
    card->settings = *settings;
    card->saved = settings->enabled;
    card->forced_off = forced_off;
    c1p_disk_init(&card->disk, now);
    fuji_pipe_init(&card->pipe, now);
    fuji_tcache_init(&card->cache);
    fuji_iolink_cfg_t cfg = {&card->pipe, &card->cache, NULL, NULL,
                             &c1p_link_ops, card, send, send_ctx};
    fuji_iolink_init(&card->link, &cfg);
    c1p_bus_reset(card, now);
}

void c1p_card_force_off(c1p_card_t *card, uint8_t forced_off)
{
    card->forced_off = forced_off;
    card->settings.enabled &= (uint8_t)~forced_off;
}

bool c1p_card_take_save(c1p_card_t *card)
{
    return __atomic_exchange_n(&card->save_due, 0, __ATOMIC_ACQ_REL) != 0;
}

void c1p_card_power_on(c1p_card_t *card)
{
    memset(card->ram, 0, sizeof(card->ram));
    fb_param_t config_mode = {0, 1};
    fuji_iolink_card_request(&card->link, FUJI_DEVICEID_FUJINET, CMD_FUJI_SET_BOOT_MODE,
                             &config_mode);
}

void c1p_card_service(c1p_card_t *card, uint32_t now)
{
    c1p_disk_service(&card->disk, &card->cache, now);
    fuji_iolink_poll(&card->link, now);
}

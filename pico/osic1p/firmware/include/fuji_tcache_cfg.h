/* fuji_tcache_cfg.h -- the Challenger 1P card's track cache: drives A and B, each
 * track a .65d's 2304 bytes as nine 256-byte blocks, and the write protect from
 * DISK_STATUS. */
#ifndef FUJI_TCACHE_CFG_H
#define FUJI_TCACHE_CFG_H

#define FUJI_TC_DRIVES  2
#define FUJI_TC_SECTOR  256
#define FUJI_TC_SPT_MAX 9
#ifndef FUJI_TC_SLOTS
#define FUJI_TC_SLOTS 16
#endif
#define FUJI_TC_PROBE_STATUS 1

#endif /* FUJI_TCACHE_CFG_H */

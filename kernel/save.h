/* What lies in the file /krox/store on the virtual disk, for the Krox kernel (store.c) and for krox-store.
   Krox changes nothing else on the disk. The file is set aside by KroxOS on Linux and stays where it is; block 0 says where its
   pieces lie and is only ever written by Linux. Then come two halves for the log, of which one is in use, and then the blocks for the
   contents of files.
     log      batches one after the other; one counts when its head fits its sum, and is written after the contents it speaks of have
              reached the disk. So it either happened as a whole or not at all, whenever the power goes.
     gen      Linux raises it once it has taken the changes over; all batches of before then mean nothing any more. */
#ifndef KROX_SAVE_H
#define KROX_SAVE_H
#include <stdint.h>
typedef struct { char magic[8]; uint32_t crc, next; uint64_t gen; uint32_t half, blocks, pad[8]; struct { uint32_t at, len; } ext[504]; } SaveHead;      /* half: blocks of a half; at: block of the partition */
typedef struct { uint32_t magic, crc; uint64_t gen, epoch, seq; uint32_t len, pad; } SaveBat;                                                            /* the half with the highest epoch is the one in use */
typedef struct { uint8_t op, pad; uint16_t plen; uint32_t len, mode, uid, gid, ns; int64_t mt; uint64_t size, cut; } SaveRec;                            /* then plen bytes: one or two paths, each with its 0; from the next multiple of 4 on the runs */
typedef struct { uint32_t idx, n, blk; } SaveRun;                                                                                                      /* pages idx.. of the file lie in blk.. of the store; blk 0: empty */
#define SAVE_MAGIC "KROXSAV1"
#define SAVE_BAT 0x5441424bu
/* C file, M folder, S link to a name, L second name, U gone with all in it, R new name, A rights and time, W contents (first cut to
   cut, then size long), N a state to keep (its number in size), B back to a state (path "m:NUMBER" of Krox, "t:NUMBER" of Linux) */
static inline uint32_t save_crc(uint32_t c, const void *v, uint64_t n) { static uint32_t t[256]; const uint8_t *b = v; if (!t[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t x = i; for (int k = 0; k < 8; k++) x = x & 1 ? x >> 1 ^ 0xedb88320u : x >> 1; t[i] = x; } c = ~c; while (n--) c = t[(c ^ *b++) & 255] ^ c >> 8; return ~c; }
/* /dev/krox-save */
typedef struct { uint32_t head, half, tail, marks; uint64_t epoch, seq, used; } SaveJoin;      /* used: a bit for each block of the store */
typedef struct { int32_t fd; uint32_t n; uint64_t size, blocks; } SaveMap;                       /* blocks: n numbers of blocks of the partition, 0 for a hole */
typedef struct { uint32_t on, dirty, half /* blocks of one */, tail, blocks, used, marks, full; uint64_t gen, epoch, seq; } SaveInfo;
enum { SV_JOIN = 0x4b01, SV_WAIT, SV_HOLD, SV_SWAP, SV_MARK, SV_BACK, SV_INFO, SV_MAP, SV_SYNC };
#endif

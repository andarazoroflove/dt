#ifndef CDE_HAMCLOCK_IPC_H
#define CDE_HAMCLOCK_IPC_H

#include <stdint.h>

#define CDE_HC_SHM_MAGIC   0x48434C4BU /* "HCLK" */
#define CDE_HC_SHM_VERSION 1U
#define CDE_HC_IN_MAGIC    0x4843494EU /* "HCIN" */

#define CDE_HC_WIDTH       1600
#define CDE_HC_HEIGHT      960

#define CDE_HC_EV_BTN_DOWN 1U
#define CDE_HC_EV_BTN_UP   2U
#define CDE_HC_EV_MOTION   3U
#define CDE_HC_EV_KEY      4U

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t width;
    uint32_t height;
    uint64_t frame_seq;
    int64_t  heartbeat;
    int32_t  pid;
    uint32_t reserved;
    uint32_t pixels[CDE_HC_WIDTH * CDE_HC_HEIGHT];
} CdeHamClockShm;

typedef struct {
    uint32_t magic;
    uint32_t type;
    int32_t  x;
    int32_t  y;
    int32_t  button;
    int32_t  key;
    uint32_t ctrl;
    uint32_t shift;
} CdeHamClockInputMsg;

#endif /* CDE_HAMCLOCK_IPC_H */

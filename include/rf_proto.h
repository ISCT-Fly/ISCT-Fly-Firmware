/* ISCT-Fly ground-station <-> flight-controller radio frames (nRF24L01+).
 *
 * This file is the single source of truth.  The flight-controller repository
 * (ISCT-Fly-Firmware) copies it verbatim into its include/ directory, so keep it
 * plain C that compiles as both C and C++.
 *
 * Both ends are little-endian Cortex-M parts; the structs are moved with memcpy.
 */
#pragma once
#include <stdint.h>

#define RFP_VERSION   1
#define RFP_CHANNEL   76                          /* 2476 MHz; only 0..83 stays inside the ISM band */
#define RFP_ADDR      { 'F', 'L', 'Y', '0', '1' } /* written in array order on both ends */
#define RFP_TX_HZ     50

enum { RFP_T_CTRL = 0x01, RFP_T_TELEM = 0x81 };

#define RFP_F_ARM   0x01  /* request arm; the FC accepts 0->1 only while motor_pm == 0 */
#define RFP_F_KILL  0x02  /* stop now + disarm; latched on the FC until a frame with flags == 0 */

/* rfp_telem_t.state bits */
#define RFP_S_ARMED   0x01
#define RFP_S_OWNER   0x02  /* the radio link currently controls the actuators */
#define RFP_S_KILLED  0x04

typedef struct __attribute__((packed)) {
    uint8_t  type;          /* RFP_T_CTRL */
    uint8_t  seq;           /* +1 every frame; the FC counts gaps as lost frames */
    uint8_t  flags;         /* RFP_F_* */
    uint8_t  rsv;
    uint16_t motor_pm;      /* 0..1000, same unit as the CLI 'M' command */
    uint16_t servo_us[3];   /* 0 = output off, else 500..2500 */
} rfp_ctrl_t;               /* 12 B */

typedef struct __attribute__((packed)) {
    uint8_t  type;          /* RFP_T_TELEM */
    uint8_t  ack_seq;       /* last seq the FC received */
    uint8_t  state;         /* RFP_S_* */
    uint8_t  rx_per_s;      /* frames received in the last second */
    uint16_t vbat_mv;
    uint16_t motor_pm;      /* actual output */
    int16_t  enc;
} rfp_telem_t;              /* 10 B, carried in the nRF24 ACK payload */

#ifdef __cplusplus
static_assert(sizeof(rfp_ctrl_t) == 12, "ctrl size");
static_assert(sizeof(rfp_telem_t) == 10, "telem size");
#else
_Static_assert(sizeof(rfp_ctrl_t) == 12, "ctrl size");
_Static_assert(sizeof(rfp_telem_t) == 10, "telem size");
#endif

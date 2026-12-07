/* Radio control rules: what one received control frame, or its absence, does to the actuators.
 * Plain C without the HAL so the rules can be unit-tested on the computer (test/test_rf_ctl). */
#ifndef RF_CTL_H
#define RF_CTL_H

#include "rf_proto.h"
#include <stdbool.h>
#include <stdint.h>

#define RFC_LINK_TIMEOUT_MS 1000u /* radio in control and no valid frame for this long -> safe stop */
#define RFC_SERVO_SAFE_US   1500u /* servo position after a link loss (same as the bridge's failsafe) */

typedef struct {
    bool owner;          /* the radio controls the actuators (a valid frame within the timeout) */
    bool killed;         /* KILL latched until a frame with flags == 0 */
    bool prev_arm;       /* ARM flag of the previous frame; starts true so arming needs a 0->1 edge */
    bool have_seq;
    uint8_t last_seq;
    uint32_t last_rx_ms;
    uint32_t frames;     /* valid frames */
    uint32_t lost;       /* gaps in the sequence numbers */
    uint32_t rejected;   /* frames with the wrong type or out-of-range values */
    uint32_t arm_refused;/* ARM 0->1 while motor_pm != 0 */
} rfc_state_t;

/* What the caller has to do after rfc_frame() / rfc_timeout().  Applied in this order:
 * safe_stop, arm, motor, servos. */
typedef struct {
    bool safe_stop;      /* act_safe_stop(): motor off + disarm */
    int8_t arm;          /* -1 no change, 0 act_arm(false), 1 act_arm(true) */
    bool motor;          /* act_motor_live(motor_pm) */
    uint16_t motor_pm;
    bool servos;         /* servo_set_us(i, servo_us[i]) for all three */
    uint16_t servo_us[3];
} rfc_out_t;

void rfc_init(rfc_state_t *s);

/* A frame came in.  len = received payload length, armed = act_armed() right now.
 * Returns false (and changes nothing but the counters) when the frame is not valid. */
bool rfc_frame(rfc_state_t *s, const uint8_t *buf, uint8_t len, bool armed, uint32_t now, rfc_out_t *o);

/* Call often.  Returns true once when the radio lost control; *o then holds the failsafe. */
bool rfc_timeout(rfc_state_t *s, uint32_t now, rfc_out_t *o);

/* RFP_S_* bits for the telemetry sent back in the ACK payload */
uint8_t rfc_state_bits(const rfc_state_t *s, bool armed);

#endif /* RF_CTL_H */

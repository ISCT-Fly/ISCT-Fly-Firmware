/* Radio control rules, see rf_ctl.h.  No HAL in here: it is also compiled by `pio test -e native`.
 *
 *   - Every valid frame refreshes the link and sets the three servos.
 *   - The first frame after USB had control stops and disarms the motor (handover).
 *   - KILL stops the motor, disarms and latches; only a frame with flags == 0 clears the latch.
 *   - ARM 0 disarms.  Arming needs an ARM 0->1 edge with motor_pm == 0, so a link that comes
 *     back with ARM still set, or a board that rebooted, never starts the motor by itself.
 *   - While armed, motor_pm goes to act_motor_live() (its 600 ms watchdog stays in force).
 *   - No valid frame for RFC_LINK_TIMEOUT_MS while in control: motor off, disarm, servos to
 *     RFC_SERVO_SAFE_US, and the radio gives control back to USB. */
#include "rf_ctl.h"
#include <string.h>

static void out_clear(rfc_out_t *o)
{
    memset(o, 0, sizeof(*o));
    o->arm = -1;
}

void rfc_init(rfc_state_t *s)
{
    memset(s, 0, sizeof(*s));
    s->prev_arm = true;
}

static bool servo_ok(uint16_t us)
{
    return us == 0 || (us >= 500u && us <= 2500u);
}

bool rfc_frame(rfc_state_t *s, const uint8_t *buf, uint8_t len, bool armed, uint32_t now, rfc_out_t *o)
{
    rfp_ctrl_t f;

    out_clear(o);
    if (len != sizeof(f) || buf[0] != RFP_T_CTRL) {
        s->rejected++;
        return false;
    }
    memcpy(&f, buf, sizeof(f));
    if (f.motor_pm > 1000u || !servo_ok(f.servo_us[0]) || !servo_ok(f.servo_us[1]) || !servo_ok(f.servo_us[2]) ||
        (f.flags & (uint8_t)~(RFP_F_ARM | RFP_F_KILL)) != 0u) {
        s->rejected++;
        return false;
    }

    if (s->have_seq) {
        uint8_t gap = (uint8_t)(f.seq - s->last_seq - 1u);
        if (gap < 128u) {
            s->lost += gap; /* larger "gaps" are repeats or a restarted bridge: not counted */
        }
    }
    s->have_seq = true;
    s->last_seq = f.seq;
    s->frames++;
    s->last_rx_ms = now;

    o->servos = true;
    memcpy(o->servo_us, f.servo_us, sizeof(o->servo_us));

    /* Taking over from USB: whatever USB had armed is stopped; the radio arms by itself. */
    if (!s->owner) {
        s->owner = true;
        s->prev_arm = true;
        if (armed) {
            o->safe_stop = true;
            armed = false;
        }
    }

    bool arm_flag = (f.flags & RFP_F_ARM) != 0u;

    if (f.flags & RFP_F_KILL) {
        s->killed = true;
        s->prev_arm = true;
        o->safe_stop = true;
        return true;
    }
    if (s->killed) {
        if (f.flags == 0u) {
            s->killed = false;
            s->prev_arm = false;
        }
        if (armed) {
            o->safe_stop = true; /* cannot normally happen; keep the latch honest */
        }
        return true;
    }
    if (!arm_flag) {
        if (armed) {
            o->arm = 0;
        }
        s->prev_arm = false;
        return true;
    }
    if (!armed) {
        bool edge = !s->prev_arm;
        s->prev_arm = true;
        if (!edge) {
            return true; /* ARM still set from before a link loss, reboot or USB disarm */
        }
        if (f.motor_pm != 0u) {
            s->arm_refused++;
            return true;
        }
        o->arm = 1;
    }
    s->prev_arm = true;
    o->motor = true;
    o->motor_pm = f.motor_pm;
    return true;
}

bool rfc_timeout(rfc_state_t *s, uint32_t now, rfc_out_t *o)
{
    out_clear(o);
    if (!s->owner || (uint32_t)(now - s->last_rx_ms) <= RFC_LINK_TIMEOUT_MS) {
        return false;
    }
    s->owner = false;
    s->prev_arm = true;
    o->safe_stop = true;
    o->servos = true;
    for (int i = 0; i < 3; i++) {
        o->servo_us[i] = RFC_SERVO_SAFE_US;
    }
    return true;
}

uint8_t rfc_state_bits(const rfc_state_t *s, bool armed)
{
    return (uint8_t)((armed ? RFP_S_ARMED : 0u) | (s->owner ? RFP_S_OWNER : 0u) | (s->killed ? RFP_S_KILLED : 0u));
}

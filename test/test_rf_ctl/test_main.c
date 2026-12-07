/* Unit tests of the radio control rules (src/rf_ctl.c):  pio test -e native */
#include "rf_ctl.h"
#include <string.h>
#include <unity.h>

static rfc_state_t s;
static rfc_out_t o;
static bool armed; /* stands in for act_armed() */
static uint8_t seq;

void setUp(void)
{
    rfc_init(&s);
    armed = false;
    seq = 0;
}

void tearDown(void) {}

/* Send one frame and apply the result to `armed` the way rf_link.c does. */
static bool frame_raw(uint8_t type, uint8_t flags, uint16_t motor, uint16_t servo, uint8_t len, uint32_t now)
{
    rfp_ctrl_t f;
    memset(&f, 0, sizeof(f));
    f.type = type;
    f.seq = seq++;
    f.flags = flags;
    f.motor_pm = motor;
    f.servo_us[0] = f.servo_us[1] = f.servo_us[2] = servo;
    bool ok = rfc_frame(&s, (const uint8_t *)&f, len, armed, now, &o);
    if (o.safe_stop) armed = false;
    if (o.arm == 0) armed = false;
    if (o.arm == 1) armed = true;
    return ok;
}

static bool frame(uint8_t flags, uint16_t motor, uint32_t now)
{
    return frame_raw(RFP_T_CTRL, flags, motor, 1500, sizeof(rfp_ctrl_t), now);
}

static void test_arm_needs_an_edge(void)
{
    TEST_ASSERT_TRUE(frame(RFP_F_ARM, 0, 0)); /* ARM already set on the first frame: ignored */
    TEST_ASSERT_FALSE(armed);
    TEST_ASSERT_FALSE(o.motor);
    TEST_ASSERT_TRUE(frame(0, 0, 20));
    TEST_ASSERT_TRUE(frame(RFP_F_ARM, 0, 40));
    TEST_ASSERT_TRUE(armed);
    TEST_ASSERT_EQUAL_INT8(1, o.arm);
    TEST_ASSERT_TRUE(frame(RFP_F_ARM, 300, 60));
    TEST_ASSERT_TRUE(o.motor);
    TEST_ASSERT_EQUAL_UINT16(300, o.motor_pm);
    TEST_ASSERT_TRUE(o.servos);
    TEST_ASSERT_EQUAL_UINT16(1500, o.servo_us[2]);
}

static void test_arm_refused_with_throttle(void)
{
    frame(0, 0, 0);
    frame(RFP_F_ARM, 200, 20); /* edge, but throttle up: refused */
    TEST_ASSERT_FALSE(armed);
    TEST_ASSERT_EQUAL_UINT32(1, s.arm_refused);
    frame(RFP_F_ARM, 0, 40); /* no new edge: still refused */
    TEST_ASSERT_FALSE(armed);
    frame(0, 0, 60);
    frame(RFP_F_ARM, 0, 80);
    TEST_ASSERT_TRUE(armed);
}

static void test_disarm(void)
{
    frame(0, 0, 0);
    frame(RFP_F_ARM, 0, 20);
    frame(RFP_F_ARM, 500, 40);
    TEST_ASSERT_TRUE(armed);
    frame(0, 500, 60);
    TEST_ASSERT_FALSE(armed);
    TEST_ASSERT_EQUAL_INT8(0, o.arm);
    TEST_ASSERT_FALSE(o.motor);
}

static void test_kill_latches_until_flags_zero(void)
{
    frame(0, 0, 0);
    frame(RFP_F_ARM, 0, 20);
    frame(RFP_F_ARM, 400, 40);
    TEST_ASSERT_TRUE(frame(RFP_F_KILL | RFP_F_ARM, 400, 60));
    TEST_ASSERT_TRUE(o.safe_stop);
    TEST_ASSERT_FALSE(armed);
    TEST_ASSERT_TRUE(s.killed);
    TEST_ASSERT_EQUAL_UINT8(RFP_S_OWNER | RFP_S_KILLED, rfc_state_bits(&s, armed));

    frame(RFP_F_ARM, 0, 80); /* still latched */
    TEST_ASSERT_FALSE(armed);
    TEST_ASSERT_FALSE(o.motor);
    TEST_ASSERT_TRUE(s.killed);
    frame(0, 0, 100); /* clears the latch, does not arm */
    TEST_ASSERT_FALSE(s.killed);
    TEST_ASSERT_FALSE(armed);
    frame(RFP_F_ARM, 0, 120);
    TEST_ASSERT_TRUE(armed);
}

static void test_link_timeout(void)
{
    frame(0, 0, 0);
    frame(RFP_F_ARM, 0, 20);
    frame(RFP_F_ARM, 300, 40);
    TEST_ASSERT_FALSE(rfc_timeout(&s, 40 + RFC_LINK_TIMEOUT_MS, &o)); /* exactly the limit: still fine */
    TEST_ASSERT_TRUE(rfc_timeout(&s, 41 + RFC_LINK_TIMEOUT_MS, &o));
    TEST_ASSERT_TRUE(o.safe_stop);
    TEST_ASSERT_TRUE(o.servos);
    TEST_ASSERT_EQUAL_UINT16(RFC_SERVO_SAFE_US, o.servo_us[0]);
    armed = false;
    TEST_ASSERT_FALSE(s.owner);
    TEST_ASSERT_FALSE(rfc_timeout(&s, 5000, &o)); /* only once */

    /* the link comes back with ARM still set: no automatic re-arm */
    frame(RFP_F_ARM, 0, 6000);
    TEST_ASSERT_TRUE(s.owner);
    TEST_ASSERT_FALSE(armed);
    frame(0, 0, 6020);
    frame(RFP_F_ARM, 0, 6040);
    TEST_ASSERT_TRUE(armed);
}

static void test_no_timeout_without_control(void)
{
    TEST_ASSERT_FALSE(rfc_timeout(&s, 100000, &o));
    TEST_ASSERT_FALSE(o.safe_stop);
}

static void test_handover_from_usb_stops_motor(void)
{
    armed = true; /* armed over USB */
    frame(RFP_F_ARM, 500, 0);
    TEST_ASSERT_TRUE(o.safe_stop);
    TEST_ASSERT_FALSE(armed);
    TEST_ASSERT_FALSE(o.motor);
}

static void test_invalid_frames_change_nothing(void)
{
    TEST_ASSERT_FALSE(frame_raw(RFP_T_TELEM, 0, 0, 1500, sizeof(rfp_ctrl_t), 0)); /* wrong type */
    TEST_ASSERT_FALSE(frame_raw(RFP_T_CTRL, 0, 0, 1500, 10, 0));                   /* wrong length */
    TEST_ASSERT_FALSE(frame_raw(RFP_T_CTRL, 0, 1001, 1500, sizeof(rfp_ctrl_t), 0)); /* throttle range */
    TEST_ASSERT_FALSE(frame_raw(RFP_T_CTRL, 0, 0, 300, sizeof(rfp_ctrl_t), 0));     /* servo range */
    TEST_ASSERT_FALSE(frame_raw(RFP_T_CTRL, 0x80, 0, 1500, sizeof(rfp_ctrl_t), 0)); /* unknown flag */
    TEST_ASSERT_EQUAL_UINT32(5, s.rejected);
    TEST_ASSERT_FALSE(s.owner);
    TEST_ASSERT_FALSE(o.servos);
    TEST_ASSERT_TRUE(frame_raw(RFP_T_CTRL, 0, 0, 0, sizeof(rfp_ctrl_t), 0)); /* servo 0 = off is valid */
    TEST_ASSERT_TRUE(s.owner);
}

static void test_lost_frame_count(void)
{
    seq = 250;
    frame(0, 0, 0);  /* 250 */
    frame(0, 0, 20); /* 251 */
    seq = 254;
    frame(0, 0, 40); /* 254: 252, 253 lost */
    frame(0, 0, 60); /* 255 */
    frame(0, 0, 80); /* 0: wraps, nothing lost */
    TEST_ASSERT_EQUAL_UINT32(2, s.lost);
    TEST_ASSERT_EQUAL_UINT32(5, s.frames);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_arm_needs_an_edge);
    RUN_TEST(test_arm_refused_with_throttle);
    RUN_TEST(test_disarm);
    RUN_TEST(test_kill_latches_until_flags_zero);
    RUN_TEST(test_link_timeout);
    RUN_TEST(test_no_timeout_without_control);
    RUN_TEST(test_handover_from_usb_stops_motor);
    RUN_TEST(test_invalid_frames_change_nothing);
    RUN_TEST(test_lost_frame_count);
    return UNITY_END();
}

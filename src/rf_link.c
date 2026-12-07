/* Radio link to the ground station (ISCT-Fly-Remote): the nRF24L01+ listens as primary receiver
 * on pipe 0, every control frame is answered by the chip's auto-ACK, and the ACK carries the
 * board's state back (ACK payload).  Frame format: include/rf_proto.h (copied verbatim from
 * ISCT-Fly-Remote/bridge).  What a frame does to the actuators: src/rf_ctl.c.
 *
 * Radio settings must match the bridge: channel RFP_CHANNEL, 250 kbps (1 Mbps when the
 * bridge's module is not a genuine '+'), 5-byte address RFP_ADDR, CRC16, auto-ACK,
 * dynamic payload length + ACK payload.  `rf ch|rate|pa` changes them until the next reboot. */
#include "app.h"
#include "rf_ctl.h"
#include "rf_drv.h"
#include <string.h>

#define CHECK_MS     250u /* look for a chip that reset (brown-out) or lost its settings */
#define STATUS_MS    10u  /* read STATUS even without an IRQ edge, in case PC4 misses one */
#define VBAT_MS      200u
#define CONFIG_PRX   0x0Fu /* CRC16, power up, primary receiver, all interrupts on IRQ */

static rfc_state_t st;
static bool up;
static uint8_t chan = RFP_CHANNEL;
static uint16_t rate_kbps = 250;
static uint8_t pa_level = 1; /* 0 = -18 dBm, 1 = -12 dBm (bridge default "LOW"), 2 = -6 dBm, 3 = 0 dBm */
static uint32_t next_check, next_status, next_vbat, sec_start;
static uint32_t sec_count, reinits;
static uint8_t rx_per_s;
static uint16_t vbat_mv;

static const char *const PA_NAME[4] = {"MIN -18 dBm", "LOW -12 dBm", "HIGH -6 dBm", "MAX 0 dBm"};

static uint8_t rf_setup_value(void)
{
    /* RF_DR_LOW (bit 5) = 250 kbps, both rate bits 0 = 1 Mbps; bit 0 set like the RF24 library */
    return (uint8_t)((rate_kbps == 250 ? 0x20u : 0x00u) | ((pa_level & 3u) << 1) | 0x01u);
}

static void load_ack(void)
{
    rfp_telem_t t;
    t.type = RFP_T_TELEM;
    t.ack_seq = st.last_seq;
    t.state = rfc_state_bits(&st, act_armed());
    t.rx_per_s = rx_per_s;
    t.vbat_mv = vbat_mv;
    t.motor_pm = motor_get_permille();
    t.enc = enc_count();
    rf_wbuf(NRF_W_ACK_PAYLOAD | 0u, (const uint8_t *)&t, sizeof(t));
}

static void apply(const rfc_out_t *o)
{
    if (o->safe_stop) {
        act_safe_stop();
    }
    if (o->arm == 0) {
        act_arm(false);
    } else if (o->arm == 1) {
        act_arm(true);
    }
    if (o->motor) {
        act_motor_live(o->motor_pm);
    }
    if (o->servos) {
        for (int i = 0; i < SERVO_COUNT && i < 3; i++) {
            servo_set_us(i, o->servo_us[i]);
        }
    }
}

static void read_vbat(void)
{
    float v = adc_vsys(adc_vdda());
    vbat_mv = v <= 0.0f ? 0u : (uint16_t)(v * 1000.0f + 0.5f);
}

void rf_link_init(void)
{
    static const uint8_t addr[5] = RFP_ADDR;

    rf_ce(false);
    rf_wreg(NRF_CONFIG, 0x0C); /* power down while configuring */
    rf_wreg(NRF_SETUP_AW, 0x03);
    rf_wreg(NRF_SETUP_RETR, 0x53);
    rf_wreg(NRF_RF_CH, chan);
    rf_wreg(NRF_RF_SETUP, rf_setup_value());
    rf_wbuf(NRF_W_REGISTER | NRF_RX_ADDR_P0, addr, 5);
    rf_wbuf(NRF_W_REGISTER | NRF_TX_ADDR, addr, 5);
    rf_wreg(NRF_EN_AA, 0x01);
    rf_wreg(NRF_EN_RXADDR, 0x01);
    rf_wreg(NRF_FEATURE, 0x06); /* EN_DPL + EN_ACK_PAY */
    if (rf_rreg(NRF_FEATURE) != 0x06) {
        uint8_t act[2] = {NRF_ACTIVATE, 0x73}, rx[2];
        rf_xfer(act, rx, 2);
        rf_wreg(NRF_FEATURE, 0x06);
    }
    rf_wreg(NRF_DYNPD, 0x01);
    rf_cmd(NRF_FLUSH_RX);
    rf_cmd(NRF_FLUSH_TX);
    rf_wreg(NRF_STATUS, ST_RX_DR | ST_TX_DS | ST_MAX_RT);
    rf_wreg(NRF_CONFIG, CONFIG_PRX);
    HAL_Delay(2); /* 1.5 ms oscillator start-up */
    read_vbat();
    load_ack();
    rf_ce(true);

    up = rf_rreg(NRF_CONFIG) == CONFIG_PRX && rf_rreg(NRF_RF_CH) == chan &&
         rf_rreg(NRF_RF_SETUP) == rf_setup_value() && rf_rreg(NRF_FEATURE) == 0x06 && rf_rreg(NRF_DYNPD) == 0x01;
    uint32_t now = HAL_GetTick();
    next_check = now + CHECK_MS;
    next_status = now;
    next_vbat = now + VBAT_MS;
    if (sec_start == 0u) {
        sec_start = now;
    }
}

/* Read every frame waiting in the RX FIFO. */
static void service(uint32_t now)
{
    uint8_t status = rf_cmd(NRF_NOP);
    if ((status & (ST_RX_DR | ST_TX_DS | ST_MAX_RT)) == 0u && (status & 0x0Eu) == 0x0Eu) {
        return; /* no flag set and RX FIFO empty (RX_P_NO = 7) */
    }
    rf_wreg(NRF_STATUS, ST_RX_DR | ST_TX_DS | ST_MAX_RT); /* clear first: a frame arriving now raises it again */

    for (int i = 0; i < 3 && !(rf_rreg(NRF_FIFO_STATUS) & FIFO_RX_EMPTY); i++) {
        uint8_t w = 0, buf[NRF_MAX_PAYLOAD];
        rf_rbuf(NRF_R_RX_PL_WID, &w, 1);
        if (w == 0u || w > NRF_MAX_PAYLOAD) {
            rf_cmd(NRF_FLUSH_RX); /* corrupt length: the datasheet says flush */
            break;
        }
        rf_rbuf(NRF_R_RX_PAYLOAD, buf, w);
        rfc_out_t o;
        if (rfc_frame(&st, buf, w, act_armed(), now, &o)) {
            apply(&o);
            sec_count++;
        }
    }
    /* Keep exactly one fresh state report queued; it rides on the ACK of the next frame. */
    if (rf_rreg(NRF_FIFO_STATUS) & FIFO_TX_EMPTY) {
        load_ack();
    }
}

void rf_link_poll(void)
{
    uint32_t now = HAL_GetTick();
    rfc_out_t o;

    if (now - sec_start >= 1000u) {
        rx_per_s = sec_count > 255u ? 255u : (uint8_t)sec_count;
        sec_count = 0;
        sec_start = now;
    }
    if ((int32_t)(now - next_vbat) >= 0) {
        next_vbat = now + VBAT_MS;
        read_vbat();
    }

    if (up && (rf_irq_low() || (int32_t)(now - next_status) >= 0)) {
        next_status = now + STATUS_MS;
        service(now);
    }

    if (rfc_timeout(&st, now, &o)) {
        apply(&o);
        P("radio link lost (no frame for %u ms): motor off, disarmed, servos %u us\n", RFC_LINK_TIMEOUT_MS,
          RFC_SERVO_SAFE_US);
    }

    if ((int32_t)(now - next_check) >= 0) {
        next_check = now + CHECK_MS;
        if (!up || rf_rreg(NRF_CONFIG) != CONFIG_PRX || rf_rreg(NRF_RF_CH) != chan) {
            reinits++;
            rf_link_init();
        }
    }
}

bool rf_link_owner(void)
{
    return st.owner;
}

bool rf_link_killed(void)
{
    return st.killed;
}

int rf_link_rx_rate(void)
{
    return rx_per_s;
}

void rf_link_print(void)
{
    P("radio link: %s, channel %u (%u MHz), %u kbps, PA %s, address FLY01\n", up ? "listening" : "NOT RESPONDING",
      chan, 2400u + chan, rate_kbps, PA_NAME[pa_level & 3u]);
    P("  control: %s%s, motor %s\n", st.owner ? "radio" : "USB / nobody", st.killed ? " (KILL latched)" : "",
      act_armed() ? "armed" : "disarmed");
    P("  frames %lu (%u/s), lost %lu, rejected %lu, arm refused %lu, last seq %u, chip re-inits %lu\n",
      (unsigned long)st.frames, rx_per_s, (unsigned long)st.lost, (unsigned long)st.rejected,
      (unsigned long)st.arm_refused, st.last_seq, (unsigned long)reinits);
}

bool rf_link_set(const char *what, int value)
{
    if (!strcmp(what, "ch") && value >= 0 && value <= 83) {
        chan = (uint8_t)value;
    } else if (!strcmp(what, "rate") && (value == 250 || value == 1000)) {
        rate_kbps = (uint16_t)value;
    } else if (!strcmp(what, "pa") && value >= 0 && value <= 3) {
        pa_level = (uint8_t)value;
    } else {
        return false;
    }
    rf_link_init();
    return true;
}

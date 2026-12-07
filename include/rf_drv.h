/* nRF24L01+ on SPI1: register map and raw access, shared by the self-test (rf.c) and the
 * radio link (rf_link.c). */
#ifndef RF_DRV_H
#define RF_DRV_H

#include <stdbool.h>
#include <stdint.h>

/* registers */
#define NRF_CONFIG      0x00
#define NRF_EN_AA       0x01
#define NRF_EN_RXADDR   0x02
#define NRF_SETUP_AW    0x03
#define NRF_SETUP_RETR  0x04
#define NRF_RF_CH       0x05
#define NRF_RF_SETUP    0x06
#define NRF_STATUS      0x07
#define NRF_RPD         0x09
#define NRF_RX_ADDR_P0  0x0A
#define NRF_TX_ADDR     0x10
#define NRF_FIFO_STATUS 0x17
#define NRF_DYNPD       0x1C
#define NRF_FEATURE     0x1D

/* commands */
#define NRF_R_REGISTER    0x00
#define NRF_W_REGISTER    0x20
#define NRF_R_RX_PAYLOAD  0x61
#define NRF_W_TX_PLD      0xA0
#define NRF_W_ACK_PAYLOAD 0xA8 /* | pipe */
#define NRF_FLUSH_TX      0xE1
#define NRF_FLUSH_RX      0xE2
#define NRF_R_RX_PL_WID   0x60
#define NRF_ACTIVATE      0x50 /* followed by 0x73: unlocks FEATURE on the non-'+' chip */
#define NRF_NOP           0xFF

/* STATUS bits */
#define ST_RX_DR  0x40
#define ST_TX_DS  0x20
#define ST_MAX_RT 0x10

/* FIFO_STATUS bits */
#define FIFO_TX_FULL  0x20
#define FIFO_TX_EMPTY 0x10
#define FIFO_RX_EMPTY 0x01

#define NRF_MAX_PAYLOAD 32

uint8_t rf_xfer(const uint8_t *tx, uint8_t *rx, uint16_t n); /* returns STATUS */
uint8_t rf_cmd(uint8_t cmd);
uint8_t rf_rreg(uint8_t reg);
void rf_wreg(uint8_t reg, uint8_t v);
void rf_wbuf(uint8_t cmd, const uint8_t *d, uint8_t n); /* n <= 32 */
void rf_rbuf(uint8_t cmd, uint8_t *d, uint8_t n);       /* n <= 32 */
void rf_ce(bool on);
bool rf_irq_low(void);

#endif /* RF_DRV_H */

/* nRF24L01+ raw SPI access (SPI1, CSN PA4, CE PA3, IRQ PC4). */
#include "rf_drv.h"
#include "app.h"
#include <string.h>

/* command byte + the largest payload the chip handles */
#define XFER_MAX (1 + NRF_MAX_PAYLOAD)

uint8_t rf_xfer(const uint8_t *tx, uint8_t *rx, uint16_t n)
{
    HAL_GPIO_WritePin(RF_CSN_PORT, RF_CSN_PIN, GPIO_PIN_RESET);
    HAL_SPI_TransmitReceive(&hspi_rf, (uint8_t *)tx, rx, n, 20);
    HAL_GPIO_WritePin(RF_CSN_PORT, RF_CSN_PIN, GPIO_PIN_SET);
    delay_us(2);
    return rx[0]; /* STATUS is clocked out with the command byte */
}

uint8_t rf_cmd(uint8_t cmd)
{
    uint8_t rx;
    return rf_xfer(&cmd, &rx, 1);
}

uint8_t rf_rreg(uint8_t reg)
{
    uint8_t tx[2] = {(uint8_t)(NRF_R_REGISTER | reg), NRF_NOP}, rx[2];
    rf_xfer(tx, rx, 2);
    return rx[1];
}

void rf_wreg(uint8_t reg, uint8_t v)
{
    uint8_t tx[2] = {(uint8_t)(NRF_W_REGISTER | reg), v}, rx[2];
    rf_xfer(tx, rx, 2);
}

void rf_wbuf(uint8_t cmd, const uint8_t *d, uint8_t n)
{
    uint8_t tx[XFER_MAX] = {cmd}, rx[XFER_MAX];
    if (n > NRF_MAX_PAYLOAD) {
        n = NRF_MAX_PAYLOAD;
    }
    memcpy(tx + 1, d, n);
    rf_xfer(tx, rx, (uint16_t)(n + 1));
}

void rf_rbuf(uint8_t cmd, uint8_t *d, uint8_t n)
{
    uint8_t tx[XFER_MAX], rx[XFER_MAX];
    if (n > NRF_MAX_PAYLOAD) {
        n = NRF_MAX_PAYLOAD;
    }
    memset(tx, NRF_NOP, sizeof(tx));
    tx[0] = cmd;
    rf_xfer(tx, rx, (uint16_t)(n + 1));
    memcpy(d, rx + 1, n);
}

void rf_ce(bool on)
{
    HAL_GPIO_WritePin(RF_CE_PORT, RF_CE_PIN, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

bool rf_irq_low(void)
{
    return HAL_GPIO_ReadPin(RF_IRQ_PORT, RF_IRQ_PIN) == GPIO_PIN_RESET;
}

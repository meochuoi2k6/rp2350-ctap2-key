/**
 * @file ssd1306.h
 * @brief Public API and FIDO2 UI screen interfaces for Solomon Systech SSD1306 OLED driver.
 *
 * Compliance: MISRA-C:2012
 */

#ifndef SSD1306_H
#define SSD1306_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app_error.h"
#include "bus_i2c_if.h"
#include "ssd1306_reg.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * 1. Driver Context & UI Enumerations
 * ========================================================================= */

/**
 * @brief FIDO2 operation outcome displayed on the RESULT screen.
 */
typedef enum {
    SSD1306_RESULT_SUCCESS  = 0U,
    SSD1306_RESULT_TIMEOUT  = 1U,
    SSD1306_RESULT_CANCELED = 2U
} ssd1306_result_t;

/**
 * @brief SSD1306 device instance context (no global state).
 */
typedef struct {
    const bus_i2c_if_t *bus;
    uint8_t             i2c_addr;
    uint8_t             framebuffer[SSD1306_FB_SIZE];
    bool                initialized;
} ssd1306_t;

/* ============================================================================
 * 2. Core Graphics & Device Control API
 * ========================================================================= */

/**
 * @brief Initialize the SSD1306 OLED controller and clear the display.
 *
 * @param[out] dev      Pointer to SSD1306 device context.
 * @param[in]  bus      Pointer to abstract I2C bus interface.
 * @param[in]  i2c_addr 7-bit I2C slave address (typically SSD1306_I2C_ADDR = 0x3CU).
 * @return APP_ERR_OK on success, or an error code from app_error.h.
 */
app_err_t ssd1306_init(ssd1306_t *dev, const bus_i2c_if_t *bus, uint8_t i2c_addr);

/**
 * @brief Clear the internal 1024-byte framebuffer (all pixels OFF).
 *
 * @param[in,out] dev Pointer to SSD1306 device context.
 */
void ssd1306_clear(ssd1306_t *dev);

/**
 * @brief Set or clear a single pixel in the framebuffer.
 *
 * Out-of-bounds coordinates (x >= 128 or y >= 64) are safely ignored.
 *
 * @param[in,out] dev Pointer to SSD1306 device context.
 * @param[in]     x   Horizontal coordinate [0..127].
 * @param[in]     y   Vertical coordinate [0..63].
 * @param[in]     on  true to turn pixel ON, false to turn pixel OFF.
 */
void ssd1306_draw_pixel(ssd1306_t *dev, uint8_t x, uint8_t y, bool on);

/**
 * @brief Draw a single 5x7 ASCII character at top-left coordinate (x, y).
 *
 * @param[in,out] dev Pointer to SSD1306 device context.
 * @param[in]     x   Top-left horizontal coordinate.
 * @param[in]     y   Top-left vertical coordinate.
 * @param[in]     ch  Printable ASCII character (0x20..0x7E).
 */
void ssd1306_draw_char(ssd1306_t *dev, uint8_t x, uint8_t y, char ch);

/**
 * @brief Draw a null-terminated ASCII string starting at (x, y) with 1px spacing.
 *
 * @param[in,out] dev Pointer to SSD1306 device context.
 * @param[in]     x   Top-left horizontal coordinate.
 * @param[in]     y   Top-left vertical coordinate.
 * @param[in]     str Null-terminated ASCII string.
 */
void ssd1306_draw_string(ssd1306_t *dev, uint8_t x, uint8_t y, const char *str);

/**
 * @brief Transmit the 1024-byte framebuffer to GDDRAM in 32-byte I2C chunks.
 *
 * @param[in] dev Pointer to initialized SSD1306 device context.
 * @return APP_OK on success, or an error code from app_error.h.
 */
app_err_t ssd1306_flush(const ssd1306_t *dev);

/* ============================================================================
 * 3. FIDO2 / CTAP2 Status Screens (5 Required States)
 * ========================================================================= */

/**
 * @brief Screen 1: Display FIDO2 key READY state.
 *
 * @param[in,out] dev          Pointer to initialized SSD1306 device context.
 * @param[in]     hw_se_active true if ATECC608B Secure Element is active, false for SW baseline.
 * @return APP_OK on success, or an error code from app_error.h.
 */
app_err_t ssd1306_show_status_ready(ssd1306_t *dev, bool hw_se_active);

/**
 * @brief Screen 2: Display MakeCredential (REGISTER) user presence prompt.
 *
 * @param[in,out] dev   Pointer to initialized SSD1306 device context.
 * @param[in]     rp_id Relying Party ID string (e.g., "webauthn.io").
 * @return APP_OK on success, or an error code from app_error.h.
 */
app_err_t ssd1306_show_status_register(ssd1306_t *dev, const char *rp_id);

/**
 * @brief Screen 3: Display GetAssertion (LOGIN) user presence prompt.
 *
 * @param[in,out] dev   Pointer to initialized SSD1306 device context.
 * @param[in]     rp_id Relying Party ID string (e.g., "github.com").
 * @return APP_OK on success, or an error code from app_error.h.
 */
app_err_t ssd1306_show_status_login(ssd1306_t *dev, const char *rp_id);

/**
 * @brief Screen 4: Display operation RESULT (SUCCESS / TIMEOUT / CANCELED).
 *
 * @param[in,out] dev    Pointer to initialized SSD1306 device context.
 * @param[in]     result Operation outcome status.
 * @return APP_OK on success, or an error code from app_error.h.
 */
app_err_t ssd1306_show_status_result(ssd1306_t *dev, ssd1306_result_t result);

/**
 * @brief Screen 5: Display authenticator INFO and current signature counter.
 *
 * @param[in,out] dev        Pointer to initialized SSD1306 device context.
 * @param[in]     sign_count Current monotonic signature counter value.
 * @return APP_OK on success, or an error code from app_error.h.
 */
app_err_t ssd1306_show_status_info(ssd1306_t *dev, uint32_t sign_count);

#ifdef __cplusplus
}
#endif

#endif /* SSD1306_H */
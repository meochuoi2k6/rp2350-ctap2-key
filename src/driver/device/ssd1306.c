/**
 * @file ssd1306.c
 * @brief Solomon Systech SSD1306 128x64 I2C OLED Device Driver implementation.
 *
 * Architectural Constraint:
 *   - Communicates exclusively via the abstract `bus_i2c_if_t` interface.
 *   - Zero vendor SDK dependencies (`hardware/i2c.h` is strictly forbidden).
 *   - Zero dynamic allocation, zero recursion, bounded stack usage (33-byte TX chunk).
 *
 * Compliance: MISRA-C:2012
 */

#include "ssd1306.h"
/* ============================================================================
 * 1. Internal Constants & 5x7 ASCII Font Table (475 Bytes: ASCII 0x20..0x7E)
 * ========================================================================= */

#define FONT5X7_FIRST_CHAR      (0x20U)
#define FONT5X7_LAST_CHAR       (0x7EU)
#define FONT5X7_NUM_CHARS       (95U)
#define FONT5X7_WIDTH           (5U)
#define FONT5X7_HEIGHT          (7U)
#define FONT5X7_CHAR_ADVANCE    (6U)  /* 5px glyph + 1px inter-character gap */
#define UINT32_MAX_DEC_DIGITS   (10U) /* Max decimal digits in uint32_t (4294967295) */

/**
 * @brief Standard 5x7 column-major bitmap font for printable ASCII (0x20..0x7E).
 *        Each character occupies 5 bytes (95 * 5 = 475 bytes in .rodata).
 *        Bit 0 = top row, Bit 6 = bottom row.
 */
static const uint8_t FONT5X7_TABLE[FONT5X7_NUM_CHARS][FONT5X7_WIDTH] = {
    { 0x00U, 0x00U, 0x00U, 0x00U, 0x00U }, /* 0x20 ' ' */
    { 0x00U, 0x00U, 0x5FU, 0x00U, 0x00U }, /* 0x21 '!' */
    { 0x00U, 0x07U, 0x00U, 0x07U, 0x00U }, /* 0x22 '"' */
    { 0x14U, 0x7FU, 0x14U, 0x7FU, 0x14U }, /* 0x23 '#' */
    { 0x24U, 0x2AU, 0x7FU, 0x2AU, 0x12U }, /* 0x24 '$' */
    { 0x23U, 0x13U, 0x08U, 0x64U, 0x62U }, /* 0x25 '%' */
    { 0x36U, 0x49U, 0x55U, 0x22U, 0x50U }, /* 0x26 '&' */
    { 0x00U, 0x05U, 0x03U, 0x00U, 0x00U }, /* 0x27 apostrophe */
    { 0x00U, 0x1CU, 0x22U, 0x41U, 0x00U }, /* 0x28 '(' */
    { 0x00U, 0x41U, 0x22U, 0x1CU, 0x00U }, /* 0x29 ')' */
    { 0x14U, 0x08U, 0x3EU, 0x08U, 0x14U }, /* 0x2A '*' */
    { 0x08U, 0x08U, 0x3EU, 0x08U, 0x08U }, /* 0x2B '+' */
    { 0x00U, 0x50U, 0x30U, 0x00U, 0x00U }, /* 0x2C ',' */
    { 0x08U, 0x08U, 0x08U, 0x08U, 0x08U }, /* 0x2D '-' */
    { 0x00U, 0x60U, 0x60U, 0x00U, 0x00U }, /* 0x2E '.' */
    { 0x20U, 0x10U, 0x08U, 0x04U, 0x02U }, /* 0x2F '/' */
    { 0x3EU, 0x51U, 0x49U, 0x45U, 0x3EU }, /* 0x30 '0' */
    { 0x00U, 0x42U, 0x7FU, 0x40U, 0x00U }, /* 0x31 '1' */
    { 0x42U, 0x61U, 0x51U, 0x49U, 0x46U }, /* 0x32 '2' */
    { 0x21U, 0x41U, 0x45U, 0x4BU, 0x31U }, /* 0x33 '3' */
    { 0x18U, 0x14U, 0x12U, 0x7FU, 0x10U }, /* 0x34 '4' */
    { 0x27U, 0x45U, 0x45U, 0x45U, 0x39U }, /* 0x35 '5' */
    { 0x3CU, 0x4AU, 0x49U, 0x49U, 0x30U }, /* 0x36 '6' */
    { 0x01U, 0x71U, 0x09U, 0x05U, 0x03U }, /* 0x37 '7' */
    { 0x36U, 0x49U, 0x49U, 0x49U, 0x36U }, /* 0x38 '8' */
    { 0x06U, 0x49U, 0x49U, 0x29U, 0x1EU }, /* 0x39 '9' */
    { 0x00U, 0x36U, 0x36U, 0x00U, 0x00U }, /* 0x3A ':' */
    { 0x00U, 0x56U, 0x36U, 0x00U, 0x00U }, /* 0x3B ';' */
    { 0x08U, 0x14U, 0x22U, 0x41U, 0x00U }, /* 0x3C '<' */
    { 0x14U, 0x14U, 0x14U, 0x14U, 0x14U }, /* 0x3D '=' */
    { 0x00U, 0x41U, 0x22U, 0x14U, 0x08U }, /* 0x3E '>' */
    { 0x02U, 0x01U, 0x51U, 0x09U, 0x06U }, /* 0x3F '?' */
    { 0x32U, 0x49U, 0x79U, 0x41U, 0x3EU }, /* 0x40 '@' */
    { 0x7EU, 0x11U, 0x11U, 0x11U, 0x7EU }, /* 0x41 'A' */
    { 0x7FU, 0x49U, 0x49U, 0x49U, 0x36U }, /* 0x42 'B' */
    { 0x3EU, 0x41U, 0x41U, 0x41U, 0x22U }, /* 0x43 'C' */
    { 0x7FU, 0x41U, 0x41U, 0x22U, 0x1CU }, /* 0x44 'D' */
    { 0x7FU, 0x49U, 0x49U, 0x49U, 0x41U }, /* 0x45 'E' */
    { 0x7FU, 0x09U, 0x09U, 0x09U, 0x01U }, /* 0x46 'F' */
    { 0x3EU, 0x41U, 0x49U, 0x49U, 0x7AU }, /* 0x47 'G' */
    { 0x7FU, 0x08U, 0x08U, 0x08U, 0x7FU }, /* 0x48 'H' */
    { 0x00U, 0x41U, 0x7FU, 0x41U, 0x00U }, /* 0x49 'I' */
    { 0x20U, 0x40U, 0x41U, 0x3FU, 0x01U }, /* 0x4A 'J' */
    { 0x7FU, 0x08U, 0x14U, 0x22U, 0x41U }, /* 0x4B 'K' */
    { 0x7FU, 0x40U, 0x40U, 0x40U, 0x40U }, /* 0x4C 'L' */
    { 0x7FU, 0x02U, 0x0CU, 0x02U, 0x7FU }, /* 0x4D 'M' */
    { 0x7FU, 0x04U, 0x08U, 0x10U, 0x7FU }, /* 0x4E 'N' */
    { 0x3EU, 0x41U, 0x41U, 0x41U, 0x3EU }, /* 0x4F 'O' */
    { 0x7FU, 0x09U, 0x09U, 0x09U, 0x06U }, /* 0x50 'P' */
    { 0x3EU, 0x41U, 0x51U, 0x21U, 0x5EU }, /* 0x51 'Q' */
    { 0x7FU, 0x09U, 0x19U, 0x29U, 0x46U }, /* 0x52 'R' */
    { 0x46U, 0x49U, 0x49U, 0x49U, 0x31U }, /* 0x53 'S' */
    { 0x01U, 0x01U, 0x7FU, 0x01U, 0x01U }, /* 0x54 'T' */
    { 0x3FU, 0x40U, 0x40U, 0x40U, 0x3FU }, /* 0x55 'U' */
    { 0x1FU, 0x20U, 0x40U, 0x20U, 0x1FU }, /* 0x56 'V' */
    { 0x3FU, 0x40U, 0x38U, 0x40U, 0x3FU }, /* 0x57 'W' */
    { 0x63U, 0x14U, 0x08U, 0x14U, 0x63U }, /* 0x58 'X' */
    { 0x07U, 0x08U, 0x70U, 0x08U, 0x07U }, /* 0x59 'Y' */
    { 0x61U, 0x51U, 0x49U, 0x45U, 0x43U }, /* 0x5A 'Z' */
    { 0x00U, 0x7FU, 0x41U, 0x41U, 0x00U }, /* 0x5B '[' */
    { 0x02U, 0x04U, 0x08U, 0x10U, 0x20U }, /* 0x5C '\' */
    { 0x00U, 0x41U, 0x41U, 0x7FU, 0x00U }, /* 0x5D ']' */
    { 0x04U, 0x02U, 0x01U, 0x02U, 0x04U }, /* 0x5E '^' */
    { 0x40U, 0x40U, 0x40U, 0x40U, 0x40U }, /* 0x5F '_' */
    { 0x00U, 0x01U, 0x02U, 0x04U, 0x00U }, /* 0x60 '`' */
    { 0x20U, 0x54U, 0x54U, 0x54U, 0x78U }, /* 0x61 'a' */
    { 0x7FU, 0x48U, 0x44U, 0x44U, 0x38U }, /* 0x62 'b' */
    { 0x38U, 0x44U, 0x44U, 0x44U, 0x20U }, /* 0x63 'c' */
    { 0x38U, 0x44U, 0x44U, 0x48U, 0x7FU }, /* 0x64 'd' */
    { 0x38U, 0x54U, 0x54U, 0x54U, 0x18U }, /* 0x65 'e' */
    { 0x08U, 0x7EU, 0x09U, 0x01U, 0x02U }, /* 0x66 'f' */
    { 0x0CU, 0x52U, 0x52U, 0x52U, 0x3EU }, /* 0x67 'g' */
    { 0x7FU, 0x08U, 0x04U, 0x04U, 0x78U }, /* 0x68 'h' */
    { 0x00U, 0x44U, 0x7DU, 0x40U, 0x00U }, /* 0x69 'i' */
    { 0x20U, 0x40U, 0x44U, 0x3DU, 0x00U }, /* 0x6A 'j' */
    { 0x7FU, 0x10U, 0x28U, 0x44U, 0x00U }, /* 0x6B 'k' */
    { 0x00U, 0x41U, 0x7FU, 0x40U, 0x00U }, /* 0x6C 'l' */
    { 0x7CU, 0x04U, 0x18U, 0x04U, 0x78U }, /* 0x6D 'm' */
    { 0x7CU, 0x08U, 0x04U, 0x04U, 0x78U }, /* 0x6E 'n' */
    { 0x38U, 0x44U, 0x44U, 0x44U, 0x38U }, /* 0x6F 'o' */
    { 0x7CU, 0x14U, 0x14U, 0x14U, 0x08U }, /* 0x70 'p' */
    { 0x08U, 0x14U, 0x14U, 0x18U, 0x7CU }, /* 0x71 'q' */
    { 0x7CU, 0x08U, 0x04U, 0x04U, 0x08U }, /* 0x72 'r' */
    { 0x48U, 0x54U, 0x54U, 0x54U, 0x20U }, /* 0x73 's' */
    { 0x04U, 0x3FU, 0x44U, 0x40U, 0x20U }, /* 0x74 't' */
    { 0x3CU, 0x40U, 0x40U, 0x20U, 0x7CU }, /* 0x75 'u' */
    { 0x1CU, 0x20U, 0x40U, 0x20U, 0x1CU }, /* 0x76 'v' */
    { 0x3CU, 0x40U, 0x30U, 0x40U, 0x3CU }, /* 0x77 'w' */
    { 0x44U, 0x28U, 0x10U, 0x28U, 0x44U }, /* 0x78 'x' */
    { 0x0CU, 0x50U, 0x50U, 0x50U, 0x3CU }, /* 0x79 'y' */
    { 0x44U, 0x64U, 0x54U, 0x4CU, 0x44U }, /* 0x7A 'z' */
    { 0x00U, 0x08U, 0x36U, 0x41U, 0x00U }, /* 0x7B '{' */
    { 0x00U, 0x00U, 0x7FU, 0x00U, 0x00U }, /* 0x7C '|' */
    { 0x00U, 0x41U, 0x36U, 0x08U, 0x00U }, /* 0x7D '}' */
    { 0x08U, 0x04U, 0x08U, 0x10U, 0x08U }  /* 0x7E '~' */
};
/**
 * @brief Standard 25-byte initialization sequence for 128x64 I2C OLED panel.
 *
 * Intended to be prefixed by SSD1306_CTRL_CMD_STREAM (0x00U) on the I2C bus.
 */
static const uint8_t SSD1306_INIT_SEQUENCE[SSD1306_INIT_SEQ_LEN] = {
    SSD1306_CMD_DISPLAY_OFF,                                      /* 0xAE: Display OFF */
    SSD1306_CMD_SET_DISPLAY_CLOCK_DIV, SSD1306_CLOCK_DIV_DEFAULT, /* 0xD5, 0x80: Clock Div */
    SSD1306_CMD_SET_MULTIPLEX,         SSD1306_MUX_64_ROWS,       /* 0xA8, 0x3F: MUX 64 */
    SSD1306_CMD_SET_DISPLAY_OFFSET,    0x00U,                     /* 0xD3, 0x00: Offset 0 */
    SSD1306_CMD_SET_START_LINE_0,                                 /* 0x40: Start Line 0 */
    SSD1306_CMD_CHARGE_PUMP,           SSD1306_CHARGE_PUMP_ENABLE,/* 0x8D, 0x14: Charge Pump ON */
    SSD1306_CMD_MEMORY_MODE,           SSD1306_ADDR_MODE_HORIZONTAL,/* 0x20, 0x00: Horizontal Mode */
    SSD1306_CMD_SEG_REMAP_REVERSE,                                /* 0xA1: Segment Remap */
    SSD1306_CMD_COM_SCAN_DEC,                                     /* 0xC8: COM Scan Dec */
    SSD1306_CMD_SET_COM_PINS,          SSD1306_COM_PINS_128X64,   /* 0xDA, 0x12: COM Pins */
    SSD1306_CMD_SET_CONTRAST,          SSD1306_CONTRAST_DEFAULT,  /* 0x81, 0xCF: Contrast */
    SSD1306_CMD_SET_PRECHARGE,         SSD1306_PRECHARGE_DEFAULT, /* 0xD9, 0xF1: Pre-charge */
    SSD1306_CMD_SET_VCOM_DETECT,       SSD1306_VCOM_LEVEL_DEFAULT,/* 0xDB, 0x40: VCOMH */
    SSD1306_CMD_DISPLAY_ALL_ON_RESUME,                            /* 0xA4: Resume RAM */
    SSD1306_CMD_NORMAL_DISPLAY,                                   /* 0xA6: Normal Display */
    SSD1306_CMD_DISPLAY_ON                                        /* 0xAF: Display ON */
};
/* ============================================================================
 * 2. Internal Static Helpers
 * ========================================================================= */

/**
 * @brief Send a command stream prefixed by SSD1306_CTRL_CMD_STREAM (0x00U).
 */
static app_err_t ssd1306_write_cmd_list(const ssd1306_t *dev,
                                        const uint8_t   *cmds,
                                        size_t           len)
{
    uint8_t tx_buf[SSD1306_INIT_SEQ_LEN + 1U];
    size_t  idx;

    if ((dev == NULL) || (dev->bus == NULL) || (dev->bus->write_timeout == NULL) || (cmds == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    if ((len == 0U) || (len > SSD1306_INIT_SEQ_LEN)) {
        return APP_ERR_INVALID_PARAM;
    }

    tx_buf[0U] = SSD1306_CTRL_CMD_STREAM;
    for (idx = 0U; idx < len; idx++) {
        tx_buf[idx + 1U] = cmds[idx];
    }

    return dev->bus->write_timeout(dev->i2c_addr,
                               tx_buf,
                               len + 1U,
                               false,
                               BUS_I2C_DEFAULT_TIMEOUT_US);
}

/**
 * @brief Draw a horizontal divider line across the display width at row y.
 */
static void ssd1306_draw_hline(ssd1306_t *dev, uint8_t y)
{
    uint8_t x;

    if (dev == NULL) {
        return;
    }

    for (x = 0U; x < SSD1306_WIDTH; x++) {
        ssd1306_draw_pixel(dev, x, y, true);
    }
}

/**
 * @brief Format an unsigned 32-bit integer into a null-terminated decimal ASCII string.
 */
static void ssd1306_u32_to_dec_str(uint32_t value, char *out_buf, size_t buf_size)
{
    char     rev_digits[UINT32_MAX_DEC_DIGITS];
    size_t   digit_count = 0U;
    size_t   out_idx     = 0U;
    uint32_t temp        = value;

    if ((out_buf == NULL) || (buf_size < 2U)) {
        return;
    }

    if (temp == 0U) {
        out_buf[0U] = '0';
        out_buf[1U] = '\0';
        return;
    }

    while ((temp > 0U) && (digit_count < UINT32_MAX_DEC_DIGITS)) {
        uint32_t rem = temp % 10U;
        rev_digits[digit_count] = (char)((uint8_t)'0' + (uint8_t)rem);
        digit_count++;
        temp /= 10U;
    }

    while ((digit_count > 0U) && (out_idx < (buf_size - 1U))) {
        digit_count--;
        out_buf[out_idx] = rev_digits[digit_count];
        out_idx++;
    }

    out_buf[out_idx] = '\0';
}

/* ============================================================================
 * 3. Public Core Graphics & Control API
 * ========================================================================= */

app_err_t ssd1306_init(ssd1306_t *dev, const bus_i2c_if_t *bus, uint8_t i2c_addr)
{
    app_err_t err;

    if ((dev == NULL) || (bus == NULL) || (bus->write_timeout == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    dev->bus         = bus;
    dev->i2c_addr    = i2c_addr;
    dev->initialized = false;

    ssd1306_clear(dev);

    err = ssd1306_write_cmd_list(dev, SSD1306_INIT_SEQUENCE, SSD1306_INIT_SEQ_LEN);
    if (err != APP_ERR_OK) {
        return err;
    }

    dev->initialized = true;

    return ssd1306_flush(dev);
}

void ssd1306_clear(ssd1306_t *dev)
{
    uint16_t idx;

    if (dev == NULL) {
        return;
    }

    for (idx = 0U; idx < SSD1306_FB_SIZE; idx++) {
        dev->framebuffer[idx] = 0x00U;
    }
}

void ssd1306_draw_pixel(ssd1306_t *dev, uint8_t x, uint8_t y, bool on)
{
    uint16_t byte_idx;
    uint8_t  bit_mask;

    if (dev == NULL) {
        return;
    }

    if ((x >= SSD1306_WIDTH) || (y >= SSD1306_HEIGHT)) {
        return;
    }

    byte_idx = (uint16_t)(((uint16_t)(y / 8U) * SSD1306_WIDTH) + (uint16_t)x);
    bit_mask = (uint8_t)(1U << (y & 7U));

    if (on) {
        dev->framebuffer[byte_idx] = (uint8_t)(dev->framebuffer[byte_idx] | bit_mask);
    } else {
        dev->framebuffer[byte_idx] = (uint8_t)(dev->framebuffer[byte_idx] & (uint8_t)(~bit_mask));
    }
}

void ssd1306_draw_char(ssd1306_t *dev, uint8_t x, uint8_t y, char ch)
{
    uint8_t code;
    uint8_t glyph_idx;
    uint8_t col;
    uint8_t row;

    if (dev == NULL) {
        return;
    }

    code = (uint8_t)ch;
    if ((code < FONT5X7_FIRST_CHAR) || (code > FONT5X7_LAST_CHAR)) {
        code = (uint8_t)'?';
    }

    glyph_idx = (uint8_t)(code - FONT5X7_FIRST_CHAR);

    for (col = 0U; col < FONT5X7_WIDTH; col++) {
        uint8_t col_bits = FONT5X7_TABLE[glyph_idx][col];
        uint8_t px       = (uint8_t)(x + col);

        if (px >= SSD1306_WIDTH) {
            break;
        }

        for (row = 0U; row < FONT5X7_HEIGHT; row++) {
            uint8_t py       = (uint8_t)(y + row);
            bool    pixel_on = (((col_bits >> row) & 1U) != 0U);

            if (py >= SSD1306_HEIGHT) {
                break;
            }

            ssd1306_draw_pixel(dev, px, py, pixel_on);
        }
    }
}

void ssd1306_draw_string(ssd1306_t *dev, uint8_t x, uint8_t y, const char *str)
{
    uint8_t cursor_x = x;
    size_t  idx      = 0U;

    if ((dev == NULL) || (str == NULL)) {
        return;
    }

    while (str[idx] != '\0') {
        if (cursor_x > (uint8_t)(SSD1306_WIDTH - FONT5X7_WIDTH)) {
            break;
        }

        ssd1306_draw_char(dev, cursor_x, y, str[idx]);
        cursor_x = (uint8_t)(cursor_x + FONT5X7_CHAR_ADVANCE);
        idx++;
    }
}

app_err_t ssd1306_flush(const ssd1306_t *dev)
{
    static const uint8_t addr_window_cmds[6U] = {
        SSD1306_CMD_COLUMN_ADDR, 0x00U, (uint8_t)(SSD1306_WIDTH - 1U),
        SSD1306_CMD_PAGE_ADDR,   0x00U, (uint8_t)(SSD1306_NUM_PAGES - 1U)
    };
    uint8_t   tx_chunk[SSD1306_FLUSH_CHUNK_SIZE + 1U];
    uint16_t  offset;
    app_err_t err;

    if ((dev == NULL) || (dev->bus == NULL) || (dev->bus->write_timeout == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    if (!dev->initialized) {
        return APP_ERR_NOT_READY;
    }

    err = ssd1306_write_cmd_list(dev, addr_window_cmds, 6U);
    if (err != APP_ERR_OK) {
        return err;
    }

    tx_chunk[0U] = SSD1306_CTRL_DATA_STREAM;

    for (offset = 0U; offset < SSD1306_FB_SIZE; offset = (uint16_t)(offset + SSD1306_FLUSH_CHUNK_SIZE)) {
        uint8_t byte_i;

        for (byte_i = 0U; byte_i < SSD1306_FLUSH_CHUNK_SIZE; byte_i++) {
            tx_chunk[byte_i + 1U] = dev->framebuffer[offset + (uint16_t)byte_i];
        }

        err = dev->bus->write_timeout(dev->i2c_addr,
                            tx_chunk,
                            (size_t)(SSD1306_FLUSH_CHUNK_SIZE + 1U),
                            false,
                            BUS_I2C_DEFAULT_TIMEOUT_US);
        if (err != APP_ERR_OK) {
            return err;
        }
    }

    return APP_ERR_OK;
}

/* ============================================================================
 * 4. FIDO2 / CTAP2 User Interface Screens
 * ========================================================================= */

app_err_t ssd1306_show_status_ready(ssd1306_t *dev, bool hw_se_active)
{
    if (dev == NULL) {
        return APP_ERR_INVALID_PARAM;
    }

    ssd1306_clear(dev);
    ssd1306_draw_string(dev, 0U, 2U, "FIDO2 KEY READY");
    ssd1306_draw_hline(dev, 12U);

    if (hw_se_active) {
        ssd1306_draw_string(dev, 0U, 22U, "Mode: HW SE Active");
        ssd1306_draw_string(dev, 0U, 34U, "Chip: ATECC608B");
    } else {
        ssd1306_draw_string(dev, 0U, 22U, "Mode: SW Baseline");
        ssd1306_draw_string(dev, 0U, 34U, "Crypto: mbedTLS");
    }

    ssd1306_draw_string(dev, 0U, 52U, "Waiting CTAP2...");
    return ssd1306_flush(dev);
}

app_err_t ssd1306_show_status_register(ssd1306_t *dev, const char *rp_id)
{
    if ((dev == NULL) || (rp_id == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    ssd1306_clear(dev);
    ssd1306_draw_string(dev, 0U, 2U, "FIDO2 REGISTER");
    ssd1306_draw_hline(dev, 12U);
    ssd1306_draw_string(dev, 0U, 20U, "RP:");
    ssd1306_draw_string(dev, 20U, 20U, rp_id);
    ssd1306_draw_string(dev, 0U, 42U, "Press BOOTSEL");
    ssd1306_draw_string(dev, 0U, 52U, "to confirm...");
    return ssd1306_flush(dev);
}

app_err_t ssd1306_show_status_login(ssd1306_t *dev, const char *rp_id)
{
    if ((dev == NULL) || (rp_id == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    ssd1306_clear(dev);
    ssd1306_draw_string(dev, 0U, 2U, "FIDO2 LOGIN");
    ssd1306_draw_hline(dev, 12U);
    ssd1306_draw_string(dev, 0U, 20U, "RP:");
    ssd1306_draw_string(dev, 20U, 20U, rp_id);
    ssd1306_draw_string(dev, 0U, 42U, "Press BOOTSEL");
    ssd1306_draw_string(dev, 0U, 52U, "to sign in...");
    return ssd1306_flush(dev);
}

app_err_t ssd1306_show_status_result(ssd1306_t *dev, ssd1306_result_t result)
{
    if (dev == NULL) {
        return APP_ERR_INVALID_PARAM;
    }

    ssd1306_clear(dev);
    ssd1306_draw_string(dev, 0U, 2U, "FIDO2 RESULT");
    ssd1306_draw_hline(dev, 12U);

    switch (result) {
        case SSD1306_RESULT_SUCCESS:
            ssd1306_draw_string(dev, 0U, 26U, "Status: SUCCESS");
            ssd1306_draw_string(dev, 0U, 42U, "Operation verified");
            break;

        case SSD1306_RESULT_TIMEOUT:
            ssd1306_draw_string(dev, 0U, 26U, "Status: TIMEOUT");
            ssd1306_draw_string(dev, 0U, 42U, "User touch expired");
            break;

        case SSD1306_RESULT_CANCELED:
            ssd1306_draw_string(dev, 0U, 26U, "Status: CANCELED");
            ssd1306_draw_string(dev, 0U, 42U, "Aborted by host");
            break;

        default:
            return APP_ERR_INVALID_PARAM;
    }

    return ssd1306_flush(dev);
}

app_err_t ssd1306_show_status_info(ssd1306_t *dev, uint32_t sign_count)
{
    char count_str[UINT32_MAX_DEC_DIGITS + 1U];

    if (dev == NULL) {
        return APP_ERR_INVALID_PARAM;
    }

    ssd1306_u32_to_dec_str(sign_count, count_str, sizeof(count_str));

    ssd1306_clear(dev);
    ssd1306_draw_string(dev, 0U, 2U, "FIDO2 KEY INFO");
    ssd1306_draw_hline(dev, 12U);
    ssd1306_draw_string(dev, 0U, 22U, "Proto: CTAP2 / FIDO2");
    ssd1306_draw_string(dev, 0U, 36U, "signCount:");
    ssd1306_draw_string(dev, 64U, 36U, count_str);
    return ssd1306_flush(dev);
}
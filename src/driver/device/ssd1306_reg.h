/**
 * @file ssd1306_reg.h
 * @brief Register, command, and hardware geometry definitions for Solomon Systech SSD1306 OLED.
 *
 * Reference: Solomon Systech SSD1306 Rev 1.1 Datasheet
 *   - §8.1.5.1 (p. 19): I2C-bus Slave Address
 *   - §8.1.5.2 (p. 20): I2C Control Byte (Co & D/C# bits)
 *   - §8.7 (p. 25): Graphic Display Data RAM (GDDRAM) Geometry
 *   - §9 (p. 28-32) & App Note (p. 62, 64): Command Table & Initialization Sequence
 *
 * Compliance: MISRA-C:2012
 */

#ifndef SSD1306_REG_H
#define SSD1306_REG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * 1. I2C Bus Addressing & Control Bytes (§8.1.5.1 - §8.1.5.2)
 * ========================================================================= */

/** @brief 7-bit I2C slave address when SA0 (D/C#) pin is tied to GND */
#define SSD1306_I2C_ADDR                  (0x3CU)

/** @brief Control byte: Co = 0, D/C# = 0 (continuous command stream) */
#define SSD1306_CTRL_CMD_STREAM           (0x00U)

/** @brief Control byte: Co = 1, D/C# = 0 (single command byte) */
#define SSD1306_CTRL_CMD_SINGLE           (0x80U)

/** @brief Control byte: Co = 0, D/C# = 1 (continuous GDDRAM data stream) */
#define SSD1306_CTRL_DATA_STREAM          (0x40U)

/* ============================================================================
 * 2. Display Geometry & GDDRAM Layout (§8.7)
 * ========================================================================= */

/** @brief OLED horizontal resolution in pixels (Columns 0..127) */
#define SSD1306_WIDTH                     (128U)

/** @brief OLED vertical resolution in pixels (Rows 0..63) */
#define SSD1306_HEIGHT                    (64U)

/** @brief Number of 8-pixel-tall vertical pages (Pages 0..7) */
#define SSD1306_NUM_PAGES                 (8U)

/** @brief Total Graphic Display Data RAM (GDDRAM) framebuffer size in bytes */
#define SSD1306_FB_SIZE                   (1024U)

/** @brief Chunk size in bytes for segmented I2C GDDRAM flush transfers */
#define SSD1306_FLUSH_CHUNK_SIZE          (32U)

/* ============================================================================
 * 3. Fundamental Command Table (§9.1)
 * ========================================================================= */

/** @brief Set Contrast Control (double-byte command: followed by 0x00U..0xFFU) */
#define SSD1306_CMD_SET_CONTRAST          (0x81U)

/** @brief Default recommended contrast value for 128x64 OLED panel */
#define SSD1306_CONTRAST_DEFAULT          (0xCFU)

/** @brief Resume display to follow GDDRAM content */
#define SSD1306_CMD_DISPLAY_ALL_ON_RESUME (0xA4U)

/** @brief Force entire display ON regardless of GDDRAM content */
#define SSD1306_CMD_DISPLAY_ALL_ON        (0xA5U)

/** @brief Normal display mode (1 in GDDRAM = pixel ON) */
#define SSD1306_CMD_NORMAL_DISPLAY        (0xA6U)

/** @brief Inverse display mode (0 in GDDRAM = pixel ON) */
#define SSD1306_CMD_INVERT_DISPLAY        (0xA7U)

/** @brief Set Display OFF (sleep mode) */
#define SSD1306_CMD_DISPLAY_OFF           (0xAEU)

/** @brief Set Display ON (normal mode) */
#define SSD1306_CMD_DISPLAY_ON            (0xAFU)

/* ============================================================================
 * 4. Addressing Setting Command Table (§9.3)
 * ========================================================================= */

/** @brief Set Memory Addressing Mode (double-byte: followed by mode byte) */
#define SSD1306_CMD_MEMORY_MODE           (0x20U)

/** @brief Horizontal Addressing Mode parameter */
#define SSD1306_ADDR_MODE_HORIZONTAL      (0x00U)

/** @brief Vertical Addressing Mode parameter */
#define SSD1306_ADDR_MODE_VERTICAL        (0x01U)

/** @brief Page Addressing Mode parameter (RESET default) */
#define SSD1306_ADDR_MODE_PAGE            (0x02U)

/** @brief Set Column Address range (triple-byte: cmd, start_col, end_col) */
#define SSD1306_CMD_COLUMN_ADDR           (0x21U)

/** @brief Set Page Address range (triple-byte: cmd, start_page, end_page) */
#define SSD1306_CMD_PAGE_ADDR             (0x22U)

/* ============================================================================
 * 5. Hardware Configuration (Panel Resolution & Layout) Commands (§9.4)
 * ========================================================================= */

/** @brief Set Display Start Line (0x40U | line, where line = 0..63) */
#define SSD1306_CMD_SET_START_LINE_0      (0x40U)

/** @brief Set Segment Re-map: column address 0 is mapped to SEG0 */
#define SSD1306_CMD_SEG_REMAP_NORMAL      (0xA0U)

/** @brief Set Segment Re-map: column address 127 is mapped to SEG0 (horizontal flip) */
#define SSD1306_CMD_SEG_REMAP_REVERSE     (0xA1U)

/** @brief Set Multiplex Ratio (double-byte: followed by MUX - 1, 0x3FU for 64MUX) */
#define SSD1306_CMD_SET_MULTIPLEX         (0xA8U)

/** @brief Multiplex ratio value for 64 rows (64 - 1 = 63 = 0x3FU) */
#define SSD1306_MUX_64_ROWS               (0x3FU)

/** @brief Set COM Output Scan Direction: normal mode (COM0 to COM[N-1]) */
#define SSD1306_CMD_COM_SCAN_INC          (0xC0U)

/** @brief Set COM Output Scan Direction: remapped mode (COM[N-1] to COM0, vertical flip) */
#define SSD1306_CMD_COM_SCAN_DEC          (0xC8U)

/** @brief Set Display Offset (double-byte: followed by vertical shift 0x00U..0x3FU) */
#define SSD1306_CMD_SET_DISPLAY_OFFSET    (0xD3U)

/** @brief Set COM Pins Hardware Configuration (double-byte: followed by config byte) */
#define SSD1306_CMD_SET_COM_PINS          (0xDAU)

/** @brief Alternative COM pin configuration, disable COM Left/Right remap (128x64) */
#define SSD1306_COM_PINS_128X64           (0x12U)

/* ============================================================================
 * 6. Timing, Driving Scheme & Charge Pump Commands (§9.5 & App Note p. 62)
 * ========================================================================= */

/** @brief Set Display Clock Divide Ratio / Oscillator Frequency (double-byte) */
#define SSD1306_CMD_SET_DISPLAY_CLOCK_DIV (0xD5U)

/** @brief Default clock divide ratio (1) and oscillator frequency (8) */
#define SSD1306_CLOCK_DIV_DEFAULT         (0x80U)

/** @brief Set Pre-charge Period (double-byte: Phase 1 & Phase 2) */
#define SSD1306_CMD_SET_PRECHARGE         (0xD9U)

/** @brief Recommended pre-charge period when using internal charge pump */
#define SSD1306_PRECHARGE_DEFAULT         (0xF1U)

/** @brief Set VCOMH Deselect Level (double-byte) */
#define SSD1306_CMD_SET_VCOM_DETECT       (0xDBU)

/** @brief VCOMH deselect level ~0.77 x VCC (0x20U) or ~0.83 x VCC (0x40U) */
#define SSD1306_VCOM_LEVEL_DEFAULT        (0x40U)

/** @brief Charge Pump Setting (double-byte: followed by enable/disable byte) */
#define SSD1306_CMD_CHARGE_PUMP           (0x8DU)

/** @brief Disable internal charge pump */
#define SSD1306_CHARGE_PUMP_DISABLE       (0x10U)

/** @brief Enable internal charge pump during display on */
#define SSD1306_CHARGE_PUMP_ENABLE        (0x14U)

/** @brief No Operation command */
#define SSD1306_CMD_NOP                   (0xE3U)

/* ============================================================================
 * 7. Standard Initialization Command Table (§9 & App Note p. 62, 64)
 * ========================================================================= */

/** @brief Total number of command bytes in the standard initialization sequence */
#define SSD1306_INIT_SEQ_LEN              (25U)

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

#ifdef __cplusplus
}
#endif

#endif /* SSD1306_REG_H */
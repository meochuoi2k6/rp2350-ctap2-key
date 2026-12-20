/**
 * @file main.c
 * @brief Điểm vào chính (Superloop Non-Blocking) của Khóa Bảo Mật FIDO2/CTAP2 trên RP2350.
 *
 * @details
 * Kiến trúc tổng thể 5 tầng được ghép nối hoàn chỉnh tại đây:
 * - Tầng BSP (`src/bsp/`): `bsp_rp2350` (LED + BOOTSEL từ SRAM), `usb_composite` (HID FIDO2 64B + CDC),
 *   `crypto_hal_impl` (tự động chọn `ATECC608B` nếu đã Lock, hoặc fallback an toàn `RP2350` HW TRNG/SHA-256 + `mbedTLS`).
 * - Tầng Driver (`src/driver/`): `i2c_bus_rp2350` (`I2C0` GPIO 4/5 @ 400 kHz), `ssd1306` (`0x3C`), `atecc608` (`0x60`).
 * - Tầng Nghiệp vụ (`src/module/`): `ui_manager`, `ctaphid`, `cbor_codec`, `ctap2`.
 * - Nguyên tắc bất biến: Mọi tác vụ chạy hợp tác (cooperative polling) trong `while (true)`,
 *   tuyệt đối không dùng `sleep_ms()` chặn cứng để `usb_composite_task()` luôn đáp ứng EP0 và `KEEPALIVE 100ms`.
 */

#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#include "app_error.h"
#include "board_bsp_if.h"
#include "bus_i2c_if.h"
#include "usb_transport_if.h"
#include "crypto_if.h"

#include "bsp_rp2350.h"
#include "usb_composite.h"
#include "crypto_hal_impl.h"

#include "i2c_bus_rp2350.h"
#include "ssd1306.h"
#include "atecc608.h"

#include "ui_manager.h"
#include "ctaphid.h"
#include "cbor_codec.h"
#include "ctap2.h"

/*--------------------------------------------------------------------
 * HẰNG SỐ & NGỮ CẢNH TĨNH CẤP ỨNG DỤNG (MISRA-C Dir 4.12)
 *--------------------------------------------------------------------*/

/** @brief Độ dài tối đa bộ đệm dòng lệnh qua cổng USB CDC Serial CLI */
#define APP_CLI_LINE_MAX_LEN        (64U)

/** @brief Thời gian giữ màn hình kết quả (SUCCESS/TIMEOUT) trên OLED trước khi về READY */
#define APP_OLED_RESULT_HOLD_MS     (2000U)

/** @brief Khóa CBOR số 8 (pinAuth) trong bản tin MakeCredential (CTAP 2.0 Mục 5.1) */
#define APP_CTAP2_MC_KEY_PIN_AUTH   (8ULL)

/** @brief Mã định danh dòng sản phẩm AAGUID (16 bytes) cho khóa Pico 2 FIDO2 */
static const uint8_t k_fido_aaguid[CTAP2_AAGUID_SIZE] = {
    0x52U, 0x50U, 0x32U, 0x33U, 0x35U, 0x30U, 0x46U, 0x49U,
    0x44U, 0x4FU, 0x32U, 0x4BU, 0x45U, 0x59U, 0x30U, 0x31U
};

/** @brief Ngữ cảnh tĩnh của các module nghiệp vụ & thiết bị I2C */
static ui_manager_t  s_ui_ctx;
static ctaphid_ctx_t s_ctaphid_ctx;
static ctap2_ctx_t   s_ctap2_ctx;
static ssd1306_t     s_oled_dev;
static atecc608_t    s_se_dev;

static bool s_oled_ready = false;
static bool s_oled_result_pending = false;
static uint32_t s_oled_ready_at_ms = 0U;
static bool s_prev_up_active = false;

/** @brief Bộ đệm lưu phản hồi GetAssertion đã tạo sẵn khi chờ người dùng bấm nút BOOTSEL */
static uint8_t  s_pending_resp[CTAPHID_MAX_MESSAGE_SIZE];
static uint16_t s_pending_resp_len = 0U;
static bool     s_has_pending_resp = false;

/** @brief Bộ đệm nhận từng dòng lệnh CLI qua USB CDC Serial (non-blocking) */
static char   s_cli_line_buf[APP_CLI_LINE_MAX_LEN];
static size_t s_cli_line_len = 0U;

/*--------------------------------------------------------------------
 * CALLBACK YIELD & TRÍCH XUẤT TÊN MIỀN CHO MÀN HÌNH OLED
 *--------------------------------------------------------------------*/

/**
 * @brief Callback nhường CPU cho USB stack trong lúc `ATECC608B` chờ `t_WHI` hoặc thực thi lệnh.
 * @param[in] yield_ctx Con trỏ ngữ cảnh truyền vào (không dùng).
 */
static void app_se_yield_cb(void *yield_ctx)
{
    (void)yield_ctx;
    usb_composite_task();
}

/**
 * @brief Trích xuất an toàn chuỗi `rp.id` từ gói CBOR `MakeCredential (0x01)` hoặc `GetAssertion (0x02)` để hiện lên OLED.
 * @param[in]  req       Con trỏ tới gói lệnh CTAP2 thô (byte đầu là mã lệnh, tiếp theo là CBOR payload).
 * @param[in]  req_len   Tổng độ dài gói lệnh `req` tính bằng bytes.
 * @param[out] out_rp_id Bộ đệm chuỗi 64 bytes nhận tên miền Relying Party (luôn kết thúc `'\0'`).
 */
static void app_extract_rp_id(
    const uint8_t *req,
    uint16_t req_len,
    char out_rp_id[CRYPTO_RP_ID_MAX_LEN])
{
    cbor_decoder_t dec;
    size_t map_pairs = 0U;
    size_t pair_idx = 0U;
    uint8_t cmd = 0U;

    (void)memset(out_rp_id, 0, CRYPTO_RP_ID_MAX_LEN);
    (void)memcpy(out_rp_id, "FIDO2 KEY", 10U);

    if ((req == NULL) || (req_len < 2U)) {
        return;
    }

    cmd = req[0];
    if (cmd == CTAP2_CMD_RESET) {
        (void)memcpy(out_rp_id, "RESET KEY", 10U);
        return;
    }

    if ((cbor_decoder_init(&dec, &req[1], (size_t)req_len - 1U) != APP_ERR_OK) ||
        (cbor_decode_map_header(&dec, &map_pairs) != APP_ERR_OK)) {
        return;
    }

    for (pair_idx = 0U; pair_idx < map_pairs; pair_idx++) {
        uint64_t key_val = 0U;
        if (cbor_decode_uint(&dec, &key_val) != APP_ERR_OK) {
            return;
        }

        if ((cmd == CTAP2_CMD_GET_ASSERTION) && (key_val == 1ULL)) {
            const char *rp_str = NULL;
            size_t rp_len = 0U;
            if (cbor_decode_tstr(&dec, &rp_str, &rp_len) == APP_ERR_OK) {
                size_t copy_len = (rp_len >= CRYPTO_RP_ID_MAX_LEN) ? (CRYPTO_RP_ID_MAX_LEN - 1U) : rp_len;
                (void)memcpy(out_rp_id, rp_str, copy_len);
                out_rp_id[copy_len] = '\0';
            }
            return;
        } else if ((cmd == CTAP2_CMD_MAKE_CREDENTIAL) && (key_val == 2ULL)) {
            size_t rp_pairs = 0U;
            size_t rp_idx = 0U;
            if (cbor_decode_map_header(&dec, &rp_pairs) != APP_ERR_OK) {
                return;
            }
            for (rp_idx = 0U; rp_idx < rp_pairs; rp_idx++) {
                const char *sub_key = NULL;
                size_t sub_len = 0U;
                if (cbor_decode_tstr(&dec, &sub_key, &sub_len) != APP_ERR_OK) {
                    return;
                }
                if ((sub_len == 2U) && (memcmp(sub_key, "id", 2U) == 0)) {
                    const char *rp_str = NULL;
                    size_t rp_len = 0U;
                    if (cbor_decode_tstr(&dec, &rp_str, &rp_len) == APP_ERR_OK) {
                        size_t copy_len = (rp_len >= CRYPTO_RP_ID_MAX_LEN) ? (CRYPTO_RP_ID_MAX_LEN - 1U) : rp_len;
                        (void)memcpy(out_rp_id, rp_str, copy_len);
                        out_rp_id[copy_len] = '\0';
                    }
                    return;
                }
                if (cbor_skip_value(&dec) != APP_ERR_OK) {
                    return;
                }
            }
            return;
        } else {
            if (cbor_skip_value(&dec) != APP_ERR_OK) {
                return;
            }
        }
    }
}

/**
 * @brief Kiểm tra không phá hủy xem CBOR Map đầu vào của lệnh CTAP2 có chứa khóa số nguyên `target_key` hay không.
 * @details Dùng để phát hiện nhanh gói `MakeCredential (0x01)` có mang theo `pinAuth` (Key `8`) trước khi
 *          bắt người dùng bấm nút `BOOTSEL`. Nếu thiết bị đã đặt PIN mà gói thiếu Key `8`, `main.c` sẽ cho
 *          chạy thẳng `ctap2_handle_cbor()` ở pha 1 để trả về `CTAP2_ERR_PIN_REQUIRED (0x36)` ngay lập tức.
 * @param[in] req        Con trỏ tới gói lệnh CTAP2 thô (byte đầu là mã lệnh, tiếp theo là CBOR payload).
 * @param[in] req_len    Tổng độ dài gói lệnh `req` tính bằng bytes.
 * @param[in] target_key Khóa số nguyên không dấu cần tìm (ví dụ `APP_CTAP2_MC_KEY_PIN_AUTH`).
 * @return bool `true` nếu tìm thấy `target_key` trong CBOR Map gốc, `false` nếu thiếu hoặc CBOR lỗi.
 */
static bool app_cbor_map_has_uint_key(
    const uint8_t *req,
    uint16_t req_len,
    uint64_t target_key)
{
    cbor_decoder_t dec;
    size_t map_pairs = 0U;
    size_t pair_idx = 0U;

    if ((req == NULL) || (req_len < 2U)) {
        return false;
    }

    if ((cbor_decoder_init(&dec, &req[1], (size_t)req_len - 1U) != APP_ERR_OK) ||
        (cbor_decode_map_header(&dec, &map_pairs) != APP_ERR_OK)) {
        return false;
    }

    for (pair_idx = 0U; pair_idx < map_pairs; pair_idx++) {
        uint64_t key_val = 0U;
        if (cbor_decode_uint(&dec, &key_val) != APP_ERR_OK) {
            return false;
        }
        if (key_val == target_key) {
            return true;
        }
        if (cbor_skip_value(&dec) != APP_ERR_OK) {
            return false;
        }
    }

    return false;
}

/**
 * @brief Cập nhật màn hình OLED khi bắt đầu một phiên chờ User Presence (bấm nút `BOOTSEL`).
 * @param[in] req     Con trỏ tới gói yêu cầu CTAP2 dùng để phân biệt Register/Login và trích tên miền.
 * @param[in] req_len Độ dài gói yêu cầu `req` tính bằng bytes.
 */
static void app_oled_show_up_prompt(const uint8_t *req, uint16_t req_len)
{
    char rp_id[CRYPTO_RP_ID_MAX_LEN];

    if (!s_oled_ready) {
        return;
    }

    app_extract_rp_id(req, req_len, rp_id);
    if ((req != NULL) && (req_len > 0U) && (req[0] == CTAP2_CMD_GET_ASSERTION)) {
        (void)ssd1306_show_status_login(&s_oled_dev, rp_id);
    } else {
        (void)ssd1306_show_status_register(&s_oled_dev, rp_id);
    }
    s_oled_result_pending = false;
}

/**
 * @brief Hiển thị thông báo kết quả (`SUCCESS` / `TIMEOUT` / `CANCELED`) lên OLED trong 2 giây (non-blocking).
 * @param[in] result Trạng thái kết quả giao dịch hiển thị lên OLED.
 * @param[in] now_ms Mốc thời gian hiện tại (ms) để hẹn giờ tự động quay lại màn hình `READY`.
 */
static void app_oled_show_result_banner(ssd1306_result_t result, uint32_t now_ms)
{
    if (!s_oled_ready) {
        return;
    }

    (void)ssd1306_show_status_result(&s_oled_dev, result);
    s_oled_ready_at_ms = now_ms + APP_OLED_RESULT_HOLD_MS;
    s_oled_result_pending = true;
}

/*--------------------------------------------------------------------
 * CẦU NỐI GIAO THỨC CTAPHID <-> CTAP2 (2-PHASE USER PRESENCE ADAPTER)
 *--------------------------------------------------------------------*/

/**
 * @brief Adapter kết nối `ctaphid_cbor_handler_fn` (2 pha UP) với `ctap2_handle_cbor()` và OLED.
 * @param[in,out] handler_context       Con trỏ ngữ cảnh `ctap2_ctx_t *` được truyền lúc `ctaphid_init()`.
 * @param[in]     request               Gói yêu cầu CTAP2 nhận từ CTAPHID.
 * @param[in]     request_len           Độ dài gói yêu cầu `request` tính bằng bytes.
 * @param[in]     user_presence_granted `false` ở pha thăm dò; `true` sau khi người dùng đã nhấn `BOOTSEL`.
 * @param[out]    response              Bộ đệm nhận gói phản hồi CTAP2 trả về cho Host.
 * @param[in,out] response_len          Con trỏ kích thước bộ đệm vào / độ dài phản hồi thực tế trả ra.
 * @param[out]    out_need_up           Đặt `true` nếu cần chờ người dùng bấm nút xác nhận User Presence.
 * @return app_err_t `APP_ERR_OK` nếu xử lý thành công, hoặc mã lỗi `app_err_t` nếu tham số/trạng thái lỗi.
 */
static app_err_t app_ctaphid_cbor_adapter(
    void *handler_context,
    const uint8_t *request,
    uint16_t request_len,
    bool user_presence_granted,
    uint8_t *response,
    uint16_t *response_len,
    bool *out_need_up)
{
    ctap2_ctx_t *ctap2_ctx = (ctap2_ctx_t *)handler_context;
    const board_bsp_if_t *bsp = bsp_rp2350_get_interface();
    app_err_t err = APP_ERR_OK;
    bool need_up = false;
    uint16_t resp_len = 0U;

    if ((ctap2_ctx == NULL) || (request == NULL) ||
        (response == NULL) || (response_len == NULL) || (out_need_up == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    *response_len = 0U;
    *out_need_up = false;

    if (!user_presence_granted) {
        s_has_pending_resp = false;
        s_pending_resp_len = 0U;

        if (request_len > 0U) {
            usb_cdc_printf("[CTAP2] RX cmd=0x%02X len=%u\r\n",
                           (unsigned int)request[0], (unsigned int)request_len);
        }

        /* Trì hoãn lệnh làm biến đổi Flash (MakeCredential / Reset) tới khi đã bấm BOOTSEL.
         * Nếu đã đặt ClientPIN mà MakeCredential thiếu pinAuth (Key 8), cho chạy thẳng
         * ctap2_handle_cbor() để trả 0x36 (PIN_REQUIRED) ngay lập tức thay vì chờ BOOTSEL vô ích. */
        bool delay_mc_for_up = false;
        if ((request_len >= 2U) && (request[0] == CTAP2_CMD_MAKE_CREDENTIAL)) {
            bool pin_set = false;
            if ((ctap2_ctx->crypto != NULL) && (ctap2_ctx->crypto->pin_get_state != NULL)) {
                if (ctap2_ctx->crypto->pin_get_state(&pin_set, NULL, NULL) != APP_ERR_OK) {
                    pin_set = false;
                }
            }
            if ((!pin_set) ||
                app_cbor_map_has_uint_key(request, request_len, APP_CTAP2_MC_KEY_PIN_AUTH)) {
                delay_mc_for_up = true;
            }
        }

        if (delay_mc_for_up || ((request_len == 1U) && (request[0] == CTAP2_CMD_RESET))) {
            *out_need_up = true;
            app_oled_show_up_prompt(request, request_len);
            usb_cdc_print("[CTAP2] Cho xac nhan nut BOOTSEL (UP)...\r\n");
            return APP_ERR_OK;
        }

        err = ctap2_handle_cbor(ctap2_ctx, request, request_len, response, &resp_len, &need_up);
        if (err != APP_ERR_OK) {
            return err;
        }

        if (need_up) {
            if (resp_len > CTAPHID_MAX_MESSAGE_SIZE) {
                return APP_ERR_OVERFLOW;
            }
            (void)memcpy(s_pending_resp, response, (size_t)resp_len);
            s_pending_resp_len = resp_len;
            s_has_pending_resp = true;
            *response_len = 0U;
            *out_need_up = true;
            app_oled_show_up_prompt(request, request_len);
            usb_cdc_print("[CTAP2] GetAssertion khop khoa -> cho BOOTSEL (UP)...\r\n");
            return APP_ERR_OK;
        }

        *response_len = resp_len;
        *out_need_up = false;
        if (resp_len > 0U) {
            usb_cdc_printf("[CTAP2] TX status=0x%02X len=%u\r\n",
                           (unsigned int)response[0], (unsigned int)resp_len);
        }
        return APP_ERR_OK;
    } else {
        if (s_has_pending_resp) {
            (void)memcpy(response, s_pending_resp, (size_t)s_pending_resp_len);
            *response_len = s_pending_resp_len;
            *out_need_up = false;

            s_has_pending_resp = false;
            s_pending_resp_len = 0U;

            if (*response_len > 0U) {
                usb_cdc_printf("[CTAP2] TX (UP OK) status=0x%02X len=%u\r\n",
                               (unsigned int)response[0], (unsigned int)(*response_len));
                app_oled_show_result_banner(
                    (response[0] == CTAP2_OK) ? SSD1306_RESULT_SUCCESS : SSD1306_RESULT_CANCELED,
                    bsp->get_time_ms());
            }
            return APP_ERR_OK;
        }

        err = ctap2_handle_cbor(ctap2_ctx, request, request_len, response, &resp_len, &need_up);
        if (err != APP_ERR_OK) {
            return err;
        }

        *response_len = resp_len;
        *out_need_up = false;
        if (resp_len > 0U) {
            usb_cdc_printf("[CTAP2] TX (UP OK) status=0x%02X len=%u\r\n",
                           (unsigned int)response[0], (unsigned int)resp_len);
            app_oled_show_result_banner(
                (response[0] == CTAP2_OK) ? SSD1306_RESULT_SUCCESS : SSD1306_RESULT_CANCELED,
                bsp->get_time_ms());
        }
        return APP_ERR_OK;
    }
}

/*--------------------------------------------------------------------
 * GIAO DIỆN CLI DEMO QUA CỔNG USB CDC SERIAL (NON-BLOCKING)
 *--------------------------------------------------------------------*/

/**
 * @brief Bơm `usb_composite_task()` trong khoảng ngắn để xả hết gói CDC TX ra Terminal mà không nghẽn USB.
 * @param[in] bsp     Hợp đồng thời gian `board_bsp_if_t`.
 * @param[in] wait_ms Thời gian bơm tối đa tính bằng mili-giây.
 */
static void app_cli_pump_usb(const board_bsp_if_t *bsp, uint32_t wait_ms)
{
    uint32_t start_ms = 0U;

    if ((bsp == NULL) || (bsp->get_time_ms == NULL)) {
        usb_composite_task();
        return;
    }

    start_ms = bsp->get_time_ms();
    usb_composite_task();
    while ((bsp->get_time_ms() - start_ms) < wait_ms) {
        usb_composite_task();
    }
}

/**
 * @brief Quét tất cả địa chỉ I2C 7-bit trên bus `I2C0` (có đánh thức thử `ATECC608B 0x60`).
 * @param[in] i2c_bus Hợp đồng giao tiếp bus `I2C0`.
 * @param[in] bsp     Hợp đồng thời gian `board_bsp_if_t` dùng khi Wake `ATECC608B`.
 */
static void app_cli_cmd_i2c_scan(const bus_i2c_if_t *i2c_bus, const board_bsp_if_t *bsp)
{
    static const uint8_t k_oled_nop_cmd[2] = { SSD1306_CTRL_CMD_SINGLE, SSD1306_CMD_NOP };
    uint8_t addr = 0U;
    uint8_t found_cnt = 0U;
    uint8_t dummy = 0U;

    usb_cdc_print("[I2C0] Dang quet GPIO 4 (SDA) / GPIO 5 (SCL) @ 400 kHz...\r\n");
    app_cli_pump_usb(bsp, 2U);

    for (addr = 0x08U; addr <= 0x77U; addr++) {
        app_err_t probe_err = i2c_bus->read_timeout(addr, &dummy, 1U, false, 2000U);

        /* SSD1306 là thiết bị Write-Only trên bus I2C (Datasheet §8.1.5.1): NACK Read, chỉ ACK Write */
        if ((probe_err != APP_ERR_OK) && (addr == SSD1306_I2C_ADDR)) {
            probe_err = i2c_bus->write_timeout(addr,
                                               k_oled_nop_cmd,
                                               sizeof(k_oled_nop_cmd),
                                               false,
                                               2000U);
        }

        /* ATECC608B ngủ ở địa chỉ 0x60 sẽ NACK cho tới khi nhận được xung Wake >= 60 us */
        if ((probe_err != APP_ERR_OK) && (addr == ATECC608_I2C_ADDR_DEFAULT)) {
            atecc608_t tmp_se;
            (void)memset(&tmp_se, 0, sizeof(tmp_se));
            tmp_se.bus = i2c_bus;
            tmp_se.bsp = bsp;
            tmp_se.i2c_addr = addr;
            tmp_se.yield_cb = &app_se_yield_cb;
            if (atecc608_wake(&tmp_se) == APP_ERR_OK) {
                (void)atecc608_idle(&tmp_se);
                probe_err = APP_ERR_OK;
            }
        }

        if (probe_err == APP_ERR_OK) {
            usb_cdc_printf("  -> Tim thay thiet bi tai 0x%02X (%s)\r\n",
                           (unsigned int)addr,
                           (addr == SSD1306_I2C_ADDR) ? "OLED SSD1306" :
                           ((addr == ATECC608_I2C_ADDR_DEFAULT) ? "ATECC608B SE" : "I2C Device"));
            app_cli_pump_usb(bsp, 2U);
            found_cnt++;
        }
        usb_composite_task();
    }

    usb_cdc_printf("[I2C0] Hoan tat: tim thay %u thiet bi.\r\n", (unsigned int)found_cnt);
    app_cli_pump_usb(bsp, 2U);
}

/**
 * @brief In thông tin định danh (Revision, Serial 9B, trạng thái khóa OTP) của chip `ATECC608B`.
 * @param[in] i2c_bus Hợp đồng giao tiếp bus `I2C0`.
 * @param[in] bsp     Hợp đồng thời gian `board_bsp_if_t`.
 */
static void app_cli_cmd_se_info(const bus_i2c_if_t *i2c_bus, const board_bsp_if_t *bsp)
{
    if (!s_se_dev.initialized) {
        if (atecc608_init(&s_se_dev, i2c_bus, bsp, ATECC608_I2C_ADDR_DEFAULT,
                          &app_se_yield_cb, NULL) != APP_ERR_OK) {
            usb_cdc_print("[SE] Khong phat hien duoc ATECC608B tai 0x60!\r\n");
            return;
        }
    }

    usb_cdc_printf("[SE] Revision: %02X %02X %02X %02X\r\n",
                   (unsigned int)s_se_dev.revision[0],
                   (unsigned int)s_se_dev.revision[1],
                   (unsigned int)s_se_dev.revision[2],
                   (unsigned int)s_se_dev.revision[3]);
    usb_cdc_printf("[SE] Serial:   %02X %02X %02X %02X %02X %02X %02X %02X %02X\r\n",
                   (unsigned int)s_se_dev.serial[0], (unsigned int)s_se_dev.serial[1],
                   (unsigned int)s_se_dev.serial[2], (unsigned int)s_se_dev.serial[3],
                   (unsigned int)s_se_dev.serial[4], (unsigned int)s_se_dev.serial[5],
                   (unsigned int)s_se_dev.serial[6], (unsigned int)s_se_dev.serial[7],
                   (unsigned int)s_se_dev.serial[8]);
    usb_cdc_printf("[SE] ConfigLocked=%s | DataLocked=%s\r\n",
                   s_se_dev.config_locked ? "YES" : "NO (Unlocked - Safe)",
                   s_se_dev.data_locked ? "YES" : "NO (Unlocked - Safe)");
    app_cli_pump_usb(bsp, 2U);
}

/**
 * @brief Gọi lệnh `ATCA_RANDOM (0x1B)` sinh và in 32 byte ngẫu nhiên từ phần cứng `ATECC608B`.
 * @param[in] i2c_bus Hợp đồng giao tiếp bus `I2C0`.
 * @param[in] bsp     Hợp đồng thời gian `board_bsp_if_t`.
 */
static void app_cli_cmd_se_rng(const bus_i2c_if_t *i2c_bus, const board_bsp_if_t *bsp)
{
    static const char k_hex_digits[17] = "0123456789ABCDEF";
    uint8_t rnd[ATECC608_RANDOM_SIZE];
    char hex_str[(ATECC608_RANDOM_SIZE * 2U) + 1U];
    size_t idx = 0U;

    if (!s_se_dev.initialized) {
        if (atecc608_init(&s_se_dev, i2c_bus, bsp, ATECC608_I2C_ADDR_DEFAULT,
                          &app_se_yield_cb, NULL) != APP_ERR_OK) {
            usb_cdc_print("[SE] Chua ket noi ATECC608B tai 0x60!\r\n");
            return;
        }
    }

    if (atecc608_random(&s_se_dev, rnd) != APP_ERR_OK) {
        usb_cdc_print("[SE] Loi doc ATCA_RANDOM (0x1B)!\r\n");
        return;
    }

    for (idx = 0U; idx < ATECC608_RANDOM_SIZE; idx++) {
        uint8_t val = rnd[idx];
        hex_str[idx * 2U]        = k_hex_digits[(val >> 4U) & 0x0FU];
        hex_str[(idx * 2U) + 1U] = k_hex_digits[val & 0x0FU];
    }
    hex_str[ATECC608_RANDOM_SIZE * 2U] = '\0';

    usb_cdc_printf("[SE] 32B Hardware RNG: %s\r\n", hex_str);
    app_cli_pump_usb(bsp, 2U);
}

/**
 * @brief Gọi lệnh `ATCA_COUNTER (0x24)` đọc và in giá trị Monotonic Counter 0 của `ATECC608B`.
 * @param[in] i2c_bus Hợp đồng giao tiếp bus `I2C0`.
 * @param[in] bsp     Hợp đồng thời gian `board_bsp_if_t`.
 */
static void app_cli_cmd_se_counter(const bus_i2c_if_t *i2c_bus, const board_bsp_if_t *bsp)
{
    uint32_t cnt = 0U;

    if (!s_se_dev.initialized) {
        if (atecc608_init(&s_se_dev, i2c_bus, bsp, ATECC608_I2C_ADDR_DEFAULT,
                          &app_se_yield_cb, NULL) != APP_ERR_OK) {
            usb_cdc_print("[SE] Chua ket noi ATECC608B tai 0x60!\r\n");
            return;
        }
    }

    if (atecc608_counter_read(&s_se_dev, 0U, &cnt) != APP_ERR_OK) {
        usb_cdc_print("[SE] Loi doc ATCA_COUNTER (0x24)!\r\n");
        return;
    }

    usb_cdc_printf("[SE] Monotonic Counter 0 = %lu\r\n", (unsigned long)cnt);
}

/**
 * @brief Tự kiểm tra các hàm mật mã ClientPIN (`ECDH P-256`, `Invalid-Curve`, `AES-256-CBC`, `PIN State`) trên Pico 2.
 * @details Chỉ dùng hợp đồng `crypto_if_t` (giữ kiến trúc 5 tầng sạch), không ghi sửa vùng nhớ Flash PIN thật.
 * @param[in] crypto Hợp đồng mật mã `crypto_if_t`.
 * @param[in] bsp    Hợp đồng thời gian `board_bsp_if_t` để nhường CPU cho USB khi in log.
 */
static void app_cli_cmd_crypto_test(const crypto_if_t *crypto, const board_bsp_if_t *bsp)
{
    uint8_t priv_a[CRYPTO_P256_PRIVKEY_SIZE];
    uint8_t pub_a[CRYPTO_P256_PUBKEY_SIZE];
    uint8_t priv_b[CRYPTO_P256_PRIVKEY_SIZE];
    uint8_t pub_b[CRYPTO_P256_PUBKEY_SIZE];
    uint8_t sec_ab[CRYPTO_SHA256_DIGEST_SIZE];
    uint8_t sec_ba[CRYPTO_SHA256_DIGEST_SIZE];
    uint8_t sec_bad[CRYPTO_SHA256_DIGEST_SIZE];
    uint8_t aes_pt[CRYPTO_AES_BLOCK_SIZE * 2U];
    uint8_t aes_ct[CRYPTO_AES_BLOCK_SIZE * 2U];
    uint8_t aes_dec[CRYPTO_AES_BLOCK_SIZE * 2U];
    size_t idx = 0U;
    bool pin_set = false;
    uint8_t pin_retries = 0U;
    bool test1_ok = false;
    bool test2_ok = false;
    bool test3_ok = false;
    bool test4_ok = false;

    if ((crypto->ecdh_keygen == NULL) || (crypto->ecdh_shared_secret == NULL) ||
        (crypto->aes256_cbc_crypt == NULL) || (crypto->pin_get_state == NULL)) {
        usb_cdc_print("[CRYPTO] Hop dong crypto_if_t thieu ham ClientPIN!\r\n");
        return;
    }

    (void)memset(priv_a, 0, sizeof(priv_a));
    (void)memset(pub_a, 0, sizeof(pub_a));
    (void)memset(priv_b, 0, sizeof(priv_b));
    (void)memset(pub_b, 0, sizeof(pub_b));
    (void)memset(sec_ab, 0, sizeof(sec_ab));
    (void)memset(sec_ba, 0, sizeof(sec_ba));
    (void)memset(sec_bad, 0, sizeof(sec_bad));
    (void)memset(aes_ct, 0, sizeof(aes_ct));
    (void)memset(aes_dec, 0, sizeof(aes_dec));
    for (idx = 0U; idx < sizeof(aes_pt); idx++) {
        aes_pt[idx] = (uint8_t)(0xA0U + (uint32_t)idx);
    }

    /* 1. ECDH P-256 Alice <-> Bob: sharedSecret phai trung khop 32 bytes */
    if ((crypto->ecdh_keygen(priv_a, pub_a) == APP_ERR_OK) &&
        (crypto->ecdh_keygen(priv_b, pub_b) == APP_ERR_OK) &&
        (crypto->ecdh_shared_secret(priv_a, pub_b, sec_ab) == APP_ERR_OK) &&
        (crypto->ecdh_shared_secret(priv_b, pub_a, sec_ba) == APP_ERR_OK) &&
        (memcmp(sec_ab, sec_ba, CRYPTO_SHA256_DIGEST_SIZE) == 0)) {
        test1_ok = true;
    }
    usb_cdc_printf("[CRYPTO] 1. ECDH P-256 sharedSecret: %s\r\n", test1_ok ? "PASS" : "FAIL");
    app_cli_pump_usb(bsp, 2U);

    /* 2. Chong Invalid-Curve Attack: dao 1 bit cua pub_b phai bi tu choi (APP_ERR_INVALID_PARAM) */
    pub_b[0] ^= 0x01U;
    if (crypto->ecdh_shared_secret(priv_a, pub_b, sec_bad) == APP_ERR_INVALID_PARAM) {
        test2_ok = true;
    }
    usb_cdc_printf("[CRYPTO] 2. ECDH Invalid-Curve Check: %s\r\n", test2_ok ? "PASS" : "FAIL");
    app_cli_pump_usb(bsp, 2U);

    /* 3. AES-256-CBC (IV=0x00*16) round-trip 32B va tu choi do dai le 15B */
    if (test1_ok &&
        (crypto->aes256_cbc_crypt(sec_ab, true, aes_pt, sizeof(aes_pt), aes_ct) == APP_ERR_OK) &&
        (memcmp(aes_ct, aes_pt, sizeof(aes_pt)) != 0) &&
        (crypto->aes256_cbc_crypt(sec_ab, false, aes_ct, sizeof(aes_ct), aes_dec) == APP_ERR_OK) &&
        (memcmp(aes_dec, aes_pt, sizeof(aes_pt)) == 0) &&
        (crypto->aes256_cbc_crypt(sec_ab, true, aes_pt, 15U, aes_ct) == APP_ERR_INVALID_PARAM)) {
        test3_ok = true;
    }
    usb_cdc_printf("[CRYPTO] 3. AES-256-CBC Round-Trip:  %s\r\n", test3_ok ? "PASS" : "FAIL");
    app_cli_pump_usb(bsp, 2U);

    /* 4. Doc trang thai PIN hien tai tu Flash v2 (khong ghi thay doi Flash) */
    if (crypto->pin_get_state(&pin_set, &pin_retries, NULL) == APP_ERR_OK) {
        test4_ok = true;
        usb_cdc_printf("[CRYPTO] 4. PIN Flash State: %s (retries=%u/%u) -> PASS\r\n",
                       pin_set ? "SET" : "UNSET",
                       (unsigned int)pin_retries,
                       (unsigned int)CRYPTO_PIN_MAX_RETRIES);
    } else {
        usb_cdc_print("[CRYPTO] 4. PIN Flash State: FAIL\r\n");
    }
    app_cli_pump_usb(bsp, 2U);

    usb_cdc_printf("[CRYPTO] Tong ket ClientPIN HAL: %s\r\n",
                   (test1_ok && test2_ok && test3_ok && test4_ok) ? "ALL 4/4 PASS" : "HAS FAILURE");

    (void)memset(priv_a, 0, sizeof(priv_a));
    (void)memset(priv_b, 0, sizeof(priv_b));
    (void)memset(sec_ab, 0, sizeof(sec_ab));
    (void)memset(sec_ba, 0, sizeof(sec_ba));
    (void)memset(sec_bad, 0, sizeof(sec_bad));
    (void)memset(aes_pt, 0, sizeof(aes_pt));
    (void)memset(aes_ct, 0, sizeof(aes_ct));
    (void)memset(aes_dec, 0, sizeof(aes_dec));
}

/**
 * @brief Thực thi một dòng lệnh nhận từ USB CDC Serial Terminal.
 * @param[in] crypto   Hợp đồng mật mã `crypto_if_t` để truy vấn trạng thái SE/Baseline.
 * @param[in] i2c_bus  Hợp đồng bus `I2C0` cho các lệnh quét/kiểm tra phần cứng.
 * @param[in] bsp      Hợp đồng thời gian `board_bsp_if_t`.
 * @param[in] cmd_line Chuỗi lệnh kết thúc `'\0'` người dùng gõ qua Terminal.
 */
static void app_cli_execute_line(
    const crypto_if_t *crypto,
    const bus_i2c_if_t *i2c_bus,
    const board_bsp_if_t *bsp,
    const char *cmd_line)
{
    if ((crypto == NULL) || (i2c_bus == NULL) || (bsp == NULL) ||
        (cmd_line == NULL) || (cmd_line[0] == '\0')) {
        return;
    }

    if (strcmp(cmd_line, "help") == 0) {
        usb_cdc_print("Lenh ho tro: help | status | i2c_scan | se_info | se_rng | se_counter | oled_test | crypto_test\r\n");
    } else if (strcmp(cmd_line, "status") == 0) {
        bool mounted = usb_composite_is_mounted();
        bool hw_se = crypto->is_hardware_se_active();
        bool pin_set = false;
        uint8_t pin_retries = CRYPTO_PIN_MAX_RETRIES;
        if (crypto->pin_get_state != NULL) {
            (void)crypto->pin_get_state(&pin_set, &pin_retries, NULL);
        }
        usb_cdc_printf("USB=%s | OLED=%s | SE=%s | Crypto=%s | PIN=%s(retries=%u)\r\n",
                       mounted ? "MOUNTED" : "NOT_MOUNTED",
                       s_oled_ready ? "READY(0x3C)" : "ABSENT",
                       s_se_dev.initialized ? "DETECTED(0x60)" : "ABSENT",
                       hw_se ? "ATECC608B_ACTIVE" : "RP2350_BASELINE_FLASH",
                       pin_set ? "SET" : "UNSET",
                       (unsigned int)pin_retries);
    } else if (strcmp(cmd_line, "i2c_scan") == 0) {
        app_cli_cmd_i2c_scan(i2c_bus, bsp);
    } else if (strcmp(cmd_line, "se_info") == 0) {
        app_cli_cmd_se_info(i2c_bus, bsp);
    } else if (strcmp(cmd_line, "se_rng") == 0) {
        app_cli_cmd_se_rng(i2c_bus, bsp);
    } else if (strcmp(cmd_line, "se_counter") == 0) {
        app_cli_cmd_se_counter(i2c_bus, bsp);
    } else if (strcmp(cmd_line, "crypto_test") == 0) {
        app_cli_cmd_crypto_test(crypto, bsp);
    } else if (strcmp(cmd_line, "oled_test") == 0) {
        if (!s_oled_ready) {
            if (ssd1306_init(&s_oled_dev, i2c_bus, SSD1306_I2C_ADDR) == APP_ERR_OK) {
                s_oled_ready = true;
            }
        }
        if (s_oled_ready) {
            (void)ssd1306_show_status_ready(&s_oled_dev, crypto->is_hardware_se_active());
            usb_cdc_print("[OLED] Da ve man hinh READY len SSD1306 (0x3C)!\r\n");
        } else {
            usb_cdc_print("[OLED] Khong tim thay man hinh SSD1306 tai 0x3C!\r\n");
        }
    } else {
        usb_cdc_printf("Khong ro lenh '%s'. Go 'help' de xem.\r\n", cmd_line);
    }
}

/**
 * @brief Thăm dò từng ký tự từ cổng CDC mà không làm nghẽn superloop.
 * @param[in] crypto  Hợp đồng mật mã `crypto_if_t`.
 * @param[in] i2c_bus Hợp đồng bus `I2C0`.
 * @param[in] bsp     Hợp đồng thời gian `board_bsp_if_t`.
 */
static void app_cli_poll(
    const crypto_if_t *crypto,
    const bus_i2c_if_t *i2c_bus,
    const board_bsp_if_t *bsp)
{
    char ch = '\0';

    while (usb_cdc_read_char(&ch)) {
        if ((ch == '\r') || (ch == '\n')) {
            s_cli_line_buf[s_cli_line_len] = '\0';
            if (s_cli_line_len > 0U) {
                app_cli_execute_line(crypto, i2c_bus, bsp, s_cli_line_buf);
                s_cli_line_len = 0U;
            }
        } else if ((ch >= ' ') && (ch <= '~')) {
            if (s_cli_line_len < (APP_CLI_LINE_MAX_LEN - 1U)) {
                s_cli_line_buf[s_cli_line_len] = ch;
                s_cli_line_len++;
            }
        } else {
            /* Bỏ qua ký tự điều khiển khác */
        }
    }
}

/*--------------------------------------------------------------------
 * HÀM MAIN (KHỞI TẠO HỆ THỐNG & SUPERLOOP)
 *--------------------------------------------------------------------*/

/**
 * @brief Điểm vào chương trình chính trên vi điều khiển `RP2350`.
 * @return int Mã thoát chuẩn C (`0` nếu thoát, thực tế chạy vòng lặp vô tận trên hệ thống nhúng).
 */
int main(void)
{
    const board_bsp_if_t *bsp = bsp_rp2350_get_interface();
    const usb_hid_if_t *usb_hid = usb_composite_get_hid_interface();
    const bus_i2c_if_t *i2c_bus = i2c_bus_rp2350_get_interface();
    const crypto_if_t *crypto = crypto_hal_get_interface();

    if (bsp->init() != APP_ERR_OK) {
        while (true) {
            /* Lỗi phần cứng nghiêm trọng khi khởi tạo BSP */
        }
    }

    if (usb_composite_init() != APP_ERR_OK) {
        while (true) {
            bsp->led_toggle();
        }
    }

    /* Khởi tạo Bus I2C0 (GPIO 4/5 @ 400 kHz) và tự động dò OLED + ATECC608B (non-fatal) */
    if (i2c_bus->init() == APP_ERR_OK) {
        if (ssd1306_init(&s_oled_dev, i2c_bus, SSD1306_I2C_ADDR) == APP_ERR_OK) {
            s_oled_ready = true;
        }
        if (atecc608_init(&s_se_dev, i2c_bus, bsp, ATECC608_I2C_ADDR_DEFAULT,
                          &app_se_yield_cb, NULL) == APP_ERR_OK) {
            crypto_hal_attach_se(&s_se_dev);
        }
    }

    if (crypto->init() != APP_ERR_OK) {
        usb_cdc_print("[ERR] Khoi tao Crypto HAL that bai!\r\n");
        while (true) {
            usb_composite_task();
        }
    }

    if (s_oled_ready) {
        (void)ssd1306_show_status_ready(&s_oled_dev, crypto->is_hardware_se_active());
    }

    if (ui_manager_init(&s_ui_ctx, bsp) != APP_ERR_OK) {
        while (true) {
            usb_composite_task();
        }
    }

    if (ctap2_init(&s_ctap2_ctx, crypto, k_fido_aaguid) != APP_ERR_OK) {
        while (true) {
            usb_composite_task();
        }
    }

    if (ctaphid_init(&s_ctaphid_ctx,
                     usb_hid,
                     bsp,
                     &s_ui_ctx,
                     &app_ctaphid_cbor_adapter,
                     &s_ctap2_ctx) != APP_ERR_OK) {
        while (true) {
            usb_composite_task();
        }
    }

    usb_cdc_print("\r\n[BOOT] RP2350 FIDO2/CTAP2 Security Key Ready! Go 'help' de xem lenh.\r\n");

    while (true) {
        uint32_t now_ms = bsp->get_time_ms();

        usb_composite_task();
        ui_manager_task(&s_ui_ctx);
        ctaphid_task(&s_ctaphid_ctx);
        app_cli_poll(crypto, i2c_bus, bsp);

        /* Nếu phiên UP vừa bị Timeout hoặc Cancel bởi người dùng -> báo TIMEOUT lên OLED */
        if (s_prev_up_active && (!s_ctaphid_ctx.up_active) && (!s_oled_result_pending)) {
            app_oled_show_result_banner(SSD1306_RESULT_TIMEOUT, now_ms);
        }
        s_prev_up_active = s_ctaphid_ctx.up_active;

        /* Tự động đưa OLED về màn hình READY sau 2 giây hiển thị kết quả (non-blocking) */
        if (s_oled_ready && s_oled_result_pending && ((int32_t)(now_ms - s_oled_ready_at_ms) >= 0)) {
            s_oled_result_pending = false;
            (void)ssd1306_show_status_ready(&s_oled_dev, crypto->is_hardware_se_active());
        }
    }

    return 0;
}

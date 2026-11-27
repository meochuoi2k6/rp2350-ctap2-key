/**
 * @file main.c
 * @brief Điểm nhập ứng dụng (Application Entry Point & Non-blocking Superloop) cho Khóa CTAP2 RP2350.
 *
 * @details
 * Kiến trúc tầng `app/` theo skill `embedded-architecture`:
 * - `main.c` chỉ thực hiện khởi tạo và điều phối vòng lặp sự kiện bất đồng bộ (Non-blocking Superloop):
 *   1. `usb_composite_task()`: Chạy TinyUSB Device Stack và bơm hàng đợi 64-byte HID.
 *   2. `ui_manager_task()`: Lấy mẫu nút `BOOTSEL` từ SRAM mỗi 10 ms (lọc dội phím 20 ms) và điều khiển LED.
 *   3. `ctaphid_process_task()`: Ghép/phân mảnh gói 64B, kiểm tra timeout 500ms, phát `KEEPALIVE` mỗi 100ms.
 *   4. `app_cli_task()`: Giao diện dòng lệnh tương tác qua cổng USB CDC Serial (`help`, `status`, `wink`, `up_test`).
 * - Hoàn toàn KHÔNG có bất kỳ lời gọi `sleep_ms()` chặn cứng nào trong `while (true)`.
 */

#include "app_error.h"
#include "board_bsp_if.h"
#include "usb_transport_if.h"
#include "bsp_rp2350.h"
#include "usb_composite.h"
#include "ui_manager.h"
#include "ctaphid.h"

#include <string.h>
#include <stdbool.h>

/** @brief Kích thước bộ đệm lệnh CLI tĩnh trên cổng CDC Serial */
#define CLI_CMD_BUF_SIZE        (64U)

/* Các đối tượng ngữ cảnh tĩnh cấp ứng dụng (MISRA-C Rule 8.7: `static`) */
static ui_manager_t  s_ui_ctx;
static ctaphid_ctx_t s_ctaphid_ctx;
static char          s_cli_buf[CLI_CMD_BUF_SIZE];
static uint8_t       s_cli_len = 0U;
static bool          s_cli_test_up_mode = false;

/**
 * @brief In bảng hướng dẫn các lệnh CLI kiểm thử Milestone 1 qua cổng USB CDC Serial.
 */
static void app_cli_print_help(void)
{
    usb_cdc_print("\r\n========================================================\r\n");
    usb_cdc_print("  RP2350 (Pico 2) CTAP2 FIDO2 Security Key - Milestone 1\r\n");
    usb_cdc_print("  Architecture: 5-Layer MISRA-C:2012 Non-Blocking Core\r\n");
    usb_cdc_print("========================================================\r\n");
    usb_cdc_print("Available CLI Commands:\r\n");
    usb_cdc_print("  help    : Show this command menu\r\n");
    usb_cdc_print("  status  : Show USB HID / CTAPHID / BOOTSEL live status\r\n");
    usb_cdc_print("  wink    : Trigger CTAPHID_WINK LED pattern on GPIO 25\r\n");
    usb_cdc_print("  up_test : Start 10s non-blocking BOOTSEL User Presence test\r\n");
    usb_cdc_print("========================================================\r\n");
}

/**
 * @brief Xử lý một dòng lệnh hoàn chỉnh khi người dùng nhấn Enter trên cổng USB CDC Serial.
 */
static void app_cli_execute_line(const char *cmd, const board_bsp_if_t *bsp)
{
    if (strcmp(cmd, "help") == 0) {
        app_cli_print_help();
    } else if (strcmp(cmd, "status") == 0) {
        uint32_t up_ms = bsp->get_time_ms();
        bool btn_held  = ui_manager_is_button_pressed(&s_ui_ctx);

        usb_cdc_printf("\r\n[STATUS] Uptime        : %lu ms\r\n", (unsigned long)up_ms);
        usb_cdc_printf("[STATUS] USB Mounted   : %s\r\n", usb_composite_is_mounted() ? "YES" : "NO");
        usb_cdc_printf("[STATUS] BOOTSEL Held  : %s\r\n", btn_held ? "PRESSED (ACTIVE)" : "RELEASED");
        usb_cdc_printf("[STATUS] CTAPHID State : %u (0=IDLE, 1=REASM, 2=WAIT_UP)\r\n",
                       (unsigned int)s_ctaphid_ctx.state);
        usb_cdc_printf("[STATUS] HID Frames    : RX=%lu, TX=%lu, KEEPALIVE=%lu\r\n",
                       (unsigned long)s_ctaphid_ctx.stat_rx_frames,
                       (unsigned long)s_ctaphid_ctx.stat_tx_frames,
                       (unsigned long)s_ctaphid_ctx.stat_keepalives);
    } else if (strcmp(cmd, "wink") == 0) {
        ui_manager_trigger_wink(&s_ui_ctx);
        usb_cdc_print("\r\n[UI] Triggered WINK LED pattern (6 rapid flashes on GPIO 25).\r\n");
    } else if (strcmp(cmd, "up_test") == 0) {
        s_cli_test_up_mode = true;
        ui_manager_request_up_start(&s_ui_ctx, 10000U);
        usb_cdc_print("\r\n[UP_TEST] Waiting up to 10 seconds for BOOTSEL press (LED rapid blink)...\r\n");
    } else if (cmd[0] != '\0') {
        usb_cdc_printf("\r\n[ERR] Unknown command '%s'. Type 'help' for list.\r\n", cmd);
    } else {
        /* Dòng trống -> chỉ in lại dấu nhắc lệnh */
    }

    usb_cdc_print("ctap2-key> ");
}

/**
 * @brief Tiến trình đọc ký tự non-blocking từ cổng USB CDC Serial và kiểm tra sự kiện nút nhấn.
 */
static void app_cli_task(const board_bsp_if_t *bsp)
{
    /* 1. Nếu đang trong chế độ kiểm thử User Presence từ CLI (`up_test`), thăm dò kết quả */
    if (s_cli_test_up_mode) {
        ui_up_result_t res = ui_manager_request_up_poll(&s_ui_ctx);
        if (res == UI_UP_APPROVED) {
            s_cli_test_up_mode = false;
            usb_cdc_print("\r\n[UP_TEST] >>> SUCCESS: BOOTSEL User Presence APPROVED! <<<\r\nctap2-key> ");
        } else if (res == UI_UP_TIMEOUT) {
            s_cli_test_up_mode = false;
            usb_cdc_print("\r\n[UP_TEST] >>> TIMEOUT: No BOOTSEL press within 10 seconds. <<<\r\nctap2-key> ");
        } else {
            /* Vẫn đang chờ non-blocking */
        }
    } else if (s_ctaphid_ctx.state != CTAPHID_STATE_WAITING_UP) {
        /* Khi ở trạng thái bình thường, nếu người dùng bấm nút BOOTSEL thì in log báo nhận diện tốt */
        if (ui_manager_consume_button_edge(&s_ui_ctx)) {
            usb_cdc_printf("\r\n[EVENT] BOOTSEL button pressed at t=%lu ms (RAM QSPI reader OK!)\r\nctap2-key> ",
                           (unsigned long)bsp->get_time_ms());
        }
    } else {
        /* Đang chờ UP cho giao dịch CTAPHID thật -> nhường quyền tiêu thụ sự kiện nút cho ctaphid */
    }

    /* 2. Đọc từng ký tự từ cổng USB CDC Serial mà không chặn CPU */
    char ch = '\0';
    while (usb_cdc_read_char(&ch)) {
        if ((ch == '\r') || (ch == '\n')) {
            s_cli_buf[s_cli_len] = '\0';
            app_cli_execute_line(s_cli_buf, bsp);
            s_cli_len = 0U;
        } else if ((ch == '\b') || ((uint8_t)ch == 0x7FU)) {
            if (s_cli_len > 0U) {
                s_cli_len = (uint8_t)(s_cli_len - 1U);
                usb_cdc_print("\b \b");
            }
        } else {
            if (s_cli_len < (CLI_CMD_BUF_SIZE - 1U)) {
                s_cli_buf[s_cli_len] = ch;
                s_cli_len = (uint8_t)(s_cli_len + 1U);
                char echo_str[2] = { ch, '\0' };
                usb_cdc_print(echo_str);
            }
        }
    }
}

/**
 * @brief Hàm `main` của firmware Khóa bảo mật CTAP2 trên RP2350 (Pico 2).
 */
int main(void)
{
    const board_bsp_if_t *bsp     = bsp_rp2350_get_interface();
    const usb_hid_if_t   *usb_hid = usb_composite_get_hid_interface();

    /* 1. Khởi tạo tầng BSP (LED GPIO 25, Nút nhấn GPIO 14 Pull-up) */
    (void)bsp->init();

    /* 2. Khởi tạo tầng USB Composite (TinyUSB HID FIDO2 0xF1D0 + CDC Serial) */
    (void)usb_composite_init();

    /* 3. Khởi tạo Module Quản lý UI & User Presence Non-blocking */
    (void)ui_manager_init(&s_ui_ctx, bsp);

    /* 4. Khởi tạo Máy trạng thái Giao vận CTAPHID 64-byte Framing */
    (void)ctaphid_init(&s_ctaphid_ctx, usb_hid, bsp, &s_ui_ctx);

    /*
     * Vòng lặp chính Bất đồng bộ (Non-blocking Superloop):
     * Mọi tác vụ đều thực thi trong vài micro-giây rồi trả quyền điều khiển ngay lập tức.
     */
    while (true) {
        usb_composite_task();
        ui_manager_task(&s_ui_ctx);
        ctaphid_process_task(&s_ctaphid_ctx);
        app_cli_task(bsp);
    }

    return 0;
}

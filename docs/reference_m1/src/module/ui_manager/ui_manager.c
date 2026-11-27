/**
 * @file ui_manager.c
 * @brief Cài đặt Module Quản lý Giao diện & Xác nhận Hiện diện (User Presence) chuẩn MISRA-C:2012.
 *
 * @details
 * Giải thích kỹ thuật cho bảo vệ đồ án:
 * 1. Tại sao chỉ lấy mẫu nút `BOOTSEL` mỗi 10 ms (`UI_BUTTON_SAMPLE_PERIOD_MS = 10U`)?
 *    - Mỗi lần đọc nút `BOOTSEL` trên `RP2350`, hàm trong SRAM phải tắt ngắt và tạm ngưng XIP
 *      Flash khoảng ~2 micro-giây. Nếu gọi liên tục ở tốc độ hàng triệu lần/giây trong `while(1)`,
 *      ta sẽ làm lãng phí băng thông bus QSPI và tăng jitter của ngắt USB.
 *    - Lấy mẫu mỗi 10 ms (tần số 100 Hz) vừa nhanh gấp 10 lần phản xạ ngón tay con người, vừa
 *      chỉ chiếm 0.02% thời gian CPU, đồng thời kết hợp thuật toán lọc dội phím 2 mẫu liên tiếp
 *      (20 ms debounce) triệt tiêu hoàn toàn nhiễu cơ khí của nút nhấn!
 * 2. Chống lỗ hổng "Giữ sẵn nút" (Anti-Pre-Press Security):
 *    - Theo chuẩn bảo mật FIDO2, nếu một vật nặng đè sẵn lên nút `BOOTSEL` từ trước khi có yêu cầu
 *      đăng nhập, khóa KHÔNG được phép tự động chấp nhận (`UI_UP_APPROVED`).
 *    - Biến `up_wait_release` bắt buộc người dùng phải nhả nút ra trước rồi mới thực hiện một
 *      lần nhấn mới (Rising edge của hành động nhấn) trong cửa sổ thời gian cho phép.
 */

#include "ui_manager.h"
#include <string.h>

/** @brief Chu kỳ lấy mẫu nút nhấn: 10 ms (100 Hz) */
#define UI_BUTTON_SAMPLE_PERIOD_MS  (10U)
/** @brief Chu kỳ đảo đèn LED khi ở trạng thái rảnh (Heartbeat): 1000 ms */
#define UI_LED_IDLE_PERIOD_MS       (1000U)
/** @brief Chu kỳ đảo đèn LED khi yêu cầu người dùng bấm nút BOOTSEL: 80 ms (~6 Hz) */
#define UI_LED_WAIT_UP_PERIOD_MS    (80U)
/** @brief Chu kỳ đảo đèn LED khi nháy WINK: 100 ms */
#define UI_LED_WINK_PERIOD_MS       (100U)
/** @brief Tổng thời gian thực hiện hiệu ứng WINK: 1200 ms (6 lần chớp) */
#define UI_WINK_DURATION_MS         (1200U)

app_err_t ui_manager_init(ui_manager_t *ui, const board_bsp_if_t *bsp)
{
    if ((ui == NULL) || (bsp == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    (void)memset(ui, 0, sizeof(ui_manager_t));
    ui->bsp          = bsp;
    ui->visual_state = UI_STATE_IDLE;

    uint32_t now_ms = bsp->get_time_ms();
    ui->last_led_toggle_ms = now_ms;
    ui->last_sample_ms     = now_ms;

    return APP_ERR_OK;
}

/**
 * @brief Cập nhật bộ lọc dội phím (Debounce) mỗi 10 ms.
 */
static void ui_update_button_debounce(ui_manager_t *ui, uint32_t now_ms)
{
    if ((now_ms - ui->last_sample_ms) < UI_BUTTON_SAMPLE_PERIOD_MS) {
        return;
    }
    ui->last_sample_ms = now_ms;

    bool raw_now = ui->bsp->button_read_raw();

    /* Nếu 2 mẫu liên tiếp cách nhau 10 ms giống hệt nhau -> trạng thái nút đã ổn định */
    if (raw_now == ui->raw_prev) {
        if (raw_now != ui->debounced_pressed) {
            ui->debounced_pressed = raw_now;
            if (raw_now) {
                /* Phát hiện sườn chuyển từ Nhả -> Nhấn */
                ui->press_edge_latched = true;
            }
        }
    }
    ui->raw_prev = raw_now;
}

/**
 * @brief Cập nhật hiệu ứng đèn Status LED theo máy trạng thái `visual_state`.
 */
static void ui_update_led_pattern(ui_manager_t *ui, uint32_t now_ms)
{
    switch (ui->visual_state) {
        case UI_STATE_IDLE:
            if ((now_ms - ui->last_led_toggle_ms) >= UI_LED_IDLE_PERIOD_MS) {
                ui->last_led_toggle_ms = now_ms;
                ui->bsp->led_toggle();
            }
            break;

        case UI_STATE_WAIT_UP:
            if ((now_ms - ui->last_led_toggle_ms) >= UI_LED_WAIT_UP_PERIOD_MS) {
                ui->last_led_toggle_ms = now_ms;
                ui->bsp->led_toggle();
            }
            break;

        case UI_STATE_PROCESSING:
            ui->bsp->led_set(true);
            break;

        case UI_STATE_WINK:
            if ((now_ms - ui->wink_start_ms) >= UI_WINK_DURATION_MS) {
                ui->visual_state = (ui->up_request_active) ? UI_STATE_WAIT_UP : UI_STATE_IDLE;
                ui->last_led_toggle_ms = now_ms;
            } else if ((now_ms - ui->last_led_toggle_ms) >= UI_LED_WINK_PERIOD_MS) {
                ui->last_led_toggle_ms = now_ms;
                ui->bsp->led_toggle();
            } else {
                /* Chưa tới thời điểm đảo trạng thái tiếp theo */
            }
            break;

        case UI_STATE_ERROR:
        default:
            ui->visual_state = UI_STATE_IDLE;
            break;
    }
}

void ui_manager_task(ui_manager_t *ui)
{
    if ((ui == NULL) || (ui->bsp == NULL)) {
        return;
    }

    uint32_t now_ms = ui->bsp->get_time_ms();
    ui_update_button_debounce(ui, now_ms);
    ui_update_led_pattern(ui, now_ms);
}

void ui_manager_trigger_wink(ui_manager_t *ui)
{
    if ((ui == NULL) || (ui->bsp == NULL)) {
        return;
    }

    uint32_t now_ms = ui->bsp->get_time_ms();
    ui->visual_state       = UI_STATE_WINK;
    ui->wink_start_ms      = now_ms;
    ui->last_led_toggle_ms = now_ms;
    ui->bsp->led_set(true);
}

void ui_manager_request_up_start(ui_manager_t *ui, uint32_t timeout_ms)
{
    if ((ui == NULL) || (ui->bsp == NULL)) {
        return;
    }

    uint32_t now_ms = ui->bsp->get_time_ms();
    ui->up_request_active  = true;
    /* Nếu lúc bắt đầu yêu cầu mà nút đang bị đè sẵn, bắt buộc chờ nhả ra trước */
    ui->up_wait_release    = ui->debounced_pressed;
    ui->press_edge_latched = false;
    ui->up_start_ms        = now_ms;
    ui->up_timeout_ms      = timeout_ms;
    ui->visual_state       = UI_STATE_WAIT_UP;
    ui->last_led_toggle_ms = now_ms;
}

ui_up_result_t ui_manager_request_up_poll(ui_manager_t *ui)
{
    if ((ui == NULL) || (ui->bsp == NULL) || (!ui->up_request_active)) {
        return UI_UP_CANCELED;
    }

    uint32_t now_ms = ui->bsp->get_time_ms();

    /* 1. Kiểm tra nếu nút từng bị giữ sẵn từ trước thì đã được nhả ra chưa */
    if (ui->up_wait_release) {
        if (!ui->debounced_pressed) {
            ui->up_wait_release    = false;
            ui->press_edge_latched = false;
        }
    } else {
        /* 2. Kiểm tra xem người dùng vừa thực hiện một cú nhấn nút mới hay chưa */
        if (ui->press_edge_latched) {
            ui->press_edge_latched = false;
            ui->up_request_active  = false;
            ui->visual_state       = UI_STATE_IDLE;
            ui->bsp->led_set(false);
            return UI_UP_APPROVED;
        }
    }

    /* 3. Kiểm tra quá hạn thời gian chờ (Timeout) */
    if ((now_ms - ui->up_start_ms) >= ui->up_timeout_ms) {
        ui->up_request_active = false;
        ui->visual_state      = UI_STATE_IDLE;
        ui->bsp->led_set(false);
        return UI_UP_TIMEOUT;
    }

    return UI_UP_PENDING;
}

void ui_manager_request_up_cancel(ui_manager_t *ui)
{
    if ((ui == NULL) || (ui->bsp == NULL)) {
        return;
    }

    ui->up_request_active  = false;
    ui->press_edge_latched = false;
    ui->visual_state       = UI_STATE_IDLE;
    ui->bsp->led_set(false);
}

bool ui_manager_is_button_pressed(const ui_manager_t *ui)
{
    if (ui == NULL) {
        return false;
    }
    return ui->debounced_pressed;
}

bool ui_manager_consume_button_edge(ui_manager_t *ui)
{
    if (ui == NULL) {
        return false;
    }

    bool latched = ui->press_edge_latched;
    ui->press_edge_latched = false;
    return latched;
}

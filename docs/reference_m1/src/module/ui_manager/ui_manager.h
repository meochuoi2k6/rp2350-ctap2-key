/**
 * @file ui_manager.h
 * @brief Module Quản lý Giao diện Người dùng & Xác nhận Hiện diện (User Presence - UP) Non-blocking.
 *
 * @details
 * Tại sao phải có `ui_manager` độc lập với `bsp_rp2350`?
 * - `bsp_rp2350` chỉ cung cấp thao tác đọc mức logic thô của nút nhấn (`button_read_raw`) và
 *   bật/tắt đèn LED (`led_set`).
 * - `ui_manager` thuộc tầng `src/module/` (0% phụ thuộc `pico-sdk`), chịu trách nhiệm:
 *   1. Lọc nhiễu dội phím (Software Debounce 20 ms) bằng máy trạng thái non-blocking.
 *   2. Quản lý các hiệu ứng nháy đèn LED trực quan (Heartbeat chậm khi Idle, nháy nhanh 5 Hz
 *      khi yêu cầu người dùng bấm nút `BOOTSEL`, nháy `WINK` khi trình duyệt tìm khóa).
 *   3. Cung cấp quy trình xin quyền User Presence (`UP`) theo kiểu bất đồng bộ (non-blocking)
 *      để trong suốt lúc chờ người dùng bấm nút (tối đa 15 giây), hệ thống vẫn gọi `tud_task()`
 *      và bắn gói `CTAPHID_KEEPALIVE (0xBB)` đúng mỗi 100 ms.
 */

#ifndef UI_MANAGER_H
#define UI_MANAGER_H

#include "app_error.h"
#include "board_bsp_if.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Các chế độ hiển thị trực quan của khóa bảo mật.
 */
typedef enum {
    UI_STATE_IDLE = 0,          /**< Trạng thái rảnh: LED nháy nhịp tim nhẹ (1 Hz) */
    UI_STATE_WAIT_UP,           /**< Đang chờ người dùng bấm nút BOOTSEL: LED nháy nhanh (10 Hz) */
    UI_STATE_PROCESSING,        /**< Đang tính toán mật mã: LED sáng liên tục */
    UI_STATE_WINK,              /**< Phản hồi lệnh CTAPHID_WINK: Nháy chuỗi 6 nhịp nhanh */
    UI_STATE_ERROR              /**< Trạng thái báo lỗi ngắn */
} ui_visual_state_t;

/**
 * @brief Kết quả thăm dò yêu cầu xác nhận hiện diện người dùng (User Presence Poll Result).
 */
typedef enum {
    UI_UP_PENDING = 0,          /**< Đang chờ người dùng nhấn nút */
    UI_UP_APPROVED,             /**< Người dùng đã nhấn nút xác nhận hợp lệ! */
    UI_UP_TIMEOUT,              /**< Hết thời gian chờ (Timeout) mà không nhấn nút */
    UI_UP_CANCELED              /**< Bị hủy bởi lệnh CTAPHID_CANCEL từ trình duyệt */
} ui_up_result_t;

/**
 * @brief Cấu trúc ngữ cảnh (Context Struct) của module UI Manager (MISRA-C: không dùng biến toàn cục trần).
 */
typedef struct {
    const board_bsp_if_t *bsp;               /**< Con trỏ giao diện phần cứng bo mạch */
    ui_visual_state_t     visual_state;      /**< Trạng thái hiển thị LED/OLED hiện tại */
    uint32_t              last_led_toggle_ms;/**< Mốc thời gian đảo trạng thái LED gần nhất */
    uint32_t              wink_start_ms;     /**< Mốc thời gian bắt đầu hiệu ứng WINK */

    /* Các biến phục vụ lọc dội phím (Debounce) 20 ms */
    uint32_t              last_sample_ms;    /**< Mốc thời gian lấy mẫu nút nhấn gần nhất */
    bool                  raw_prev;          /**< Trạng thái thô ở lần lấy mẫu trước */
    bool                  debounced_pressed; /**< Trạng thái nút nhấn đã qua lọc nhiễu */
    bool                  press_edge_latched;/**< Cờ chốt sườn nhấn mới (Rising Edge của hành động nhấn) */

    /* Các biến phục vụ phiên xin quyền User Presence (UP Request) */
    bool                  up_request_active; /**< Cờ báo đang trong phiên chờ người dùng bấm nút */
    bool                  up_wait_release;   /**< Chờ người dùng nhả nút cũ trước khi nhận lần nhấn mới */
    uint32_t              up_start_ms;       /**< Thời điểm bắt đầu chờ UP */
    uint32_t              up_timeout_ms;     /**< Thời hạn chờ tối đa (ví dụ: 15000 ms) */
} ui_manager_t;

/**
 * @brief Khởi tạo đối tượng quản lý giao diện người dùng.
 * @param[out] ui  Con trỏ tới cấu trúc ngữ cảnh `ui_manager_t`.
 * @param[in]  bsp Con trỏ tới bảng giao diện phần cứng `board_bsp_if_t`.
 * @return app_err_t APP_ERR_OK nếu thành công.
 */
app_err_t ui_manager_init(ui_manager_t *ui, const board_bsp_if_t *bsp);

/**
 * @brief Tiến trình cập nhật non-blocking cho UI Manager (lọc dội phím & điều khiển nhịp LED).
 * @note BẮT BUỘC gọi liên tục trong vòng lặp `main()`.
 * @param[in,out] ui Con trỏ tới cấu trúc ngữ cảnh `ui_manager_t`.
 */
void ui_manager_task(ui_manager_t *ui);

/**
 * @brief Kích hoạt hiệu ứng nháy đèn nhận diện khóa (`CTAPHID_WINK`).
 * @param[in,out] ui Con trỏ tới cấu trúc ngữ cảnh `ui_manager_t`.
 */
void ui_manager_trigger_wink(ui_manager_t *ui);

/**
 * @brief Bắt đầu một phiên chờ người dùng bấm nút `BOOTSEL` (Non-blocking User Presence).
 * @param[in,out] ui         Con trỏ tới cấu trúc ngữ cảnh `ui_manager_t`.
 * @param[in]     timeout_ms Thời gian chờ tối đa tính bằng ms (ví dụ: 15000U).
 */
void ui_manager_request_up_start(ui_manager_t *ui, uint32_t timeout_ms);

/**
 * @brief Kiểm tra kết quả phiên chờ người dùng bấm nút (Non-blocking Poll).
 * @param[in,out] ui Con trỏ tới cấu trúc ngữ cảnh `ui_manager_t`.
 * @return ui_up_result_t `UI_UP_PENDING`, `UI_UP_APPROVED`, hoặc `UI_UP_TIMEOUT`.
 */
ui_up_result_t ui_manager_request_up_poll(ui_manager_t *ui);

/**
 * @brief Hủy phiên chờ người dùng bấm nút hiện tại (khi nhận lệnh `CTAPHID_CANCEL`).
 * @param[in,out] ui Con trỏ tới cấu trúc ngữ cảnh `ui_manager_t`.
 */
void ui_manager_request_up_cancel(ui_manager_t *ui);

/**
 * @brief Kiểm tra nhanh trạng thái nút nhấn đã lọc dội phím (dùng cho CLI test).
 * @param[in] ui Con trỏ hằng tới cấu trúc ngữ cảnh `ui_manager_t`.
 * @return bool `true` nếu nút đang được nhấn giữ.
 */
bool ui_manager_is_button_pressed(const ui_manager_t *ui);

/**
 * @brief Lấy và xóa cờ sự kiện vừa có 1 lần bấm nút mới (dùng cho CLI test).
 * @param[in,out] ui Con trỏ tới cấu trúc ngữ cảnh `ui_manager_t`.
 * @return bool `true` nếu phát hiện 1 sườn nhấn nút mới.
 */
bool ui_manager_consume_button_edge(ui_manager_t *ui);

#ifdef __cplusplus
}
#endif

#endif /* UI_MANAGER_H */

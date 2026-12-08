/**
 * @file ui_manager.h
 * @brief Khai bao giao dien cua module UI Manager.
 *
 * @details
 * Module UI Manager quan ly:
 * - Trang thai nut nhan va loc doi phim (Button Debounce).
 * - Hieu ung LED bang may trang thai (LED Finite State Machine).
 * - Phien xac nhan User Presence (UP).
 *
 * Module chi giao tiep voi phan cung thong qua board_bsp_if_t.
 * Khong su dung truc tiep cac ham cua Pico SDK hoac TinyUSB.
 */

#ifndef UI_MANAGER_H
#define UI_MANAGER_H

#include <stdbool.h>
#include <stdint.h>

#include "app_error.h"
#include "board_bsp_if.h"

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================
 * 1. CAC HANG SO CAU HINH
 * ========================================================= */

/* Chu ky lay mau nut nhan */
#define UI_BUTTON_SAMPLE_PERIOD_MS (10U)

/* Thoi gian on dinh toi thieu cua tin hieu nut nhan */
#define UI_BUTTON_DEBOUNCE_MS (20U)

/* Chu ky dao LED trong trang thai IDLE */
#define UI_LED_IDLE_PERIOD_MS (500U)

/* Chu ky dao LED trong trang thai WAIT_UP */
#define UI_LED_WAIT_UP_PERIOD_MS (100U)

/* Thoi gian giua hai lan dao LED trong hieu ung WINK */
#define UI_WINK_TOGGLE_PERIOD_MS (100U)

/* Tong thoi gian hieu ung WINK */
#define UI_WINK_DURATION_MS (600U)

/* So lan dao trang thai LED trong hieu ung WINK */
#define UI_WINK_TOGGLE_COUNT (6U)

/* Thoi gian cho User Presence mac dinh */
#define UI_UP_DEFAULT_TIMEOUT_MS (15000U)


/* =========================================================
 * 2. CAC KIEU DU LIEU (ENUM)
 * ========================================================= */

/**
 * @brief Cac trang thai hien thi cua UI Manager.
 */
typedef enum
{
    UI_STATE_IDLE = 0,       /* Thiet bi dang o trang thai cho */
    UI_STATE_WAIT_UP,        /* Dang cho nguoi dung xac nhan */
    UI_STATE_PROCESSING,     /* Dang xu ly yeu cau */
    UI_STATE_WINK            /* Dang thuc hien hieu ung nhay LED */
} ui_visual_state_t;


/**
 * @brief Ket qua cua mot phien yeu cau User Presence.
 */
typedef enum
{
    UI_UP_RESULT_IDLE = 0,   /* Chua co phien UP nao */
    UI_UP_RESULT_PENDING,    /* Dang cho nguoi dung nhan nut */
    UI_UP_RESULT_GRANTED,    /* Nguoi dung da xac nhan */
    UI_UP_RESULT_TIMEOUT,    /* Het thoi gian cho */
    UI_UP_RESULT_CANCELED    /* Phien UP da bi huy */
} ui_up_result_t;


/* =========================================================
 * 3. CAU TRUC DU LIEU UI MANAGER
 * ========================================================= */

/**
 * @brief Luu tru toan bo trang thai cua module UI Manager.
 *
 * @details
 * Cac bien trong cau truc nay duoc su dung de:
 * - Quan ly giao dien phan cung BSP.
 * - Xu ly Button Debounce.
 * - Dieu khien LED FSM.
 * - Quan ly phien User Presence.
 */
typedef struct
{
    /* Giao dien phan cung */
    const board_bsp_if_t *bsp;

    /* Trang thai LED */
    ui_visual_state_t visual_state;
    bool led_state;
    uint32_t last_led_update_ms;

    /* Trang thai Button Debounce */
    uint32_t last_button_sample_ms;
    uint32_t raw_candidate_since_ms;
    bool raw_candidate_pressed;
    bool debounced_pressed;
    bool press_edge_latched;

    /* Trang thai hieu ung WINK */
    uint8_t wink_toggle_count;

    /* Trang thai User Presence */
    bool up_active;
    bool up_wait_release;
    uint32_t up_start_ms;
    uint32_t up_timeout_ms;
    ui_up_result_t up_result;

} ui_manager_t;


/* =========================================================
 * 4. CAC HAM GIAO DIEN CONG KHAI (PUBLIC API)
 * ========================================================= */

/**
 * @brief Khoi tao module UI Manager.
 *
 * @param[in,out] ui Con tro den cau truc UI Manager.
 * @param[in] bsp Con tro den giao dien phan cung.
 *
 * @return APP_ERR_OK neu thanh cong.
 * @return APP_ERR_INVALID_PARAM neu tham so khong hop le.
 */
app_err_t ui_manager_init(
    ui_manager_t *ui,
    const board_bsp_if_t *bsp
);


/**
 * @brief Ham cap nhat chinh cua UI Manager.
 *
 * @details Goi lap lai trong superloop de cap nhat Button Debounce,
 *          User Presence va LED State Machine. Ham non-blocking.
 *
 * @param[in,out] ui Con tro den cau truc UI Manager.
 */
void ui_manager_task(ui_manager_t *ui);


/**
 * @brief Kich hoat hieu ung LED WINK.
 *
 * @param[in,out] ui Con tro den cau truc UI Manager.
 */
void ui_manager_trigger_wink(ui_manager_t *ui);


/**
 * @brief Chuyen UI Manager vao hoac thoat khoi trang thai PROCESSING.
 *
 * @details API bo sung de module khac thong bao tien trinh xu ly.
 *
 * @param[in,out] ui Con tro den cau truc UI Manager.
 * @param[in] processing true: bat PROCESSING; false: roi PROCESSING.
 */
void ui_manager_set_processing(
    ui_manager_t *ui,
    bool processing
);


/**
 * @brief Bat dau mot phien cho xac nhan User Presence.
 *
 * @param[in,out] ui Con tro den cau truc UI Manager.
 * @param[in] timeout_ms Thoi gian cho toi da, tinh bang ms.
 *                        Neu bang 0, su dung timeout mac dinh.
 */
void ui_manager_request_up_start(
    ui_manager_t *ui,
    uint32_t timeout_ms
);


/**
 * @brief Kiem tra ket qua phien User Presence.
 *
 * @param[in] ui Con tro den cau truc UI Manager.
 * @return Ket qua hien tai cua phien UP.
 */
ui_up_result_t ui_manager_request_up_poll(ui_manager_t *ui);


/**
 * @brief Huy phien User Presence dang hoat dong.
 *
 * @param[in,out] ui Con tro den cau truc UI Manager.
 */
void ui_manager_request_up_cancel(ui_manager_t *ui);


/**
 * @brief Kiem tra trang thai nut nhan da qua Debounce.
 *
 * @param[in] ui Con tro den cau truc UI Manager.
 * @return true neu nut dang duoc nhan; false neu dang nha.
 */
bool ui_manager_is_button_pressed(const ui_manager_t *ui);


/**
 * @brief Doc va xoa co su kien nhan nut moi.
 *
 * @param[in,out] ui Con tro den cau truc UI Manager.
 * @return true neu co su kien nhan moi; false neu khong co.
 */
bool ui_manager_consume_button_edge(ui_manager_t *ui);


#ifdef __cplusplus
}
#endif

#endif /* UI_MANAGER_H */

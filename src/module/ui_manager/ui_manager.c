/**
 * @file ui_manager.c
 * @brief Cai dat module UI Manager.
 *
 * Module quan ly Button Debounce, LED FSM va User Presence.
 * Module chi giao tiep voi phan cung thong qua board_bsp_if_t.
 */

#include "ui_manager.h"

#include <stddef.h>


/* =========================================================
 * 1. CAC HAM NOI BO
 * ========================================================= */

/* Kiem tra context va cac callback BSP ma UI Manager can dung. */
static bool ui_manager_context_is_valid(const ui_manager_t *ui)
{
    bool valid = false;

    if ((ui != NULL) &&
        (ui->bsp != NULL) &&
        (ui->bsp->get_time_ms != NULL) &&
        (ui->bsp->led_set != NULL) &&
        (ui->bsp->button_read_raw != NULL))
    {
        valid = true;
    }

    return valid;
}


/* Chi goi BSP khi trang thai LED can thay doi. */
static void ui_manager_write_led(ui_manager_t *ui, bool on)
{
    if (ui->led_state != on)
    {
        ui->bsp->led_set(on);
        ui->led_state = on;
    }
}


/* =========================================================
 * 2. BUTTON DEBOUNCE
 * ========================================================= */

/*
 * Lay mau nut moi moi 10 ms.
 * Chap nhan trang thai moi sau khi tin hieu on dinh du 20 ms.
 * Ham khong su dung delay(), nen khong chan chuong trinh.
 */
static void ui_manager_update_button(
    ui_manager_t *ui,
    uint32_t now_ms)
{
    bool raw_pressed;

    if ((now_ms - ui->last_button_sample_ms) <
        UI_BUTTON_SAMPLE_PERIOD_MS)
    {
        return;
    }

    ui->last_button_sample_ms = now_ms;
    raw_pressed = ui->bsp->button_read_raw();

    if (raw_pressed != ui->raw_candidate_pressed)
    {
        ui->raw_candidate_pressed = raw_pressed;
        ui->raw_candidate_since_ms = now_ms;
    }
    else if ((raw_pressed != ui->debounced_pressed) &&
             ((now_ms - ui->raw_candidate_since_ms) >=
              UI_BUTTON_DEBOUNCE_MS))
    {
        ui->debounced_pressed = raw_pressed;

        /* Chi tao su kien khi chuyen tu nha nut sang nhan nut. */
        if (raw_pressed)
        {
            ui->press_edge_latched = true;
        }
    }
}


/* =========================================================
 * 3. USER PRESENCE
 * ========================================================= */

static void ui_manager_update_up(
    ui_manager_t *ui,
    uint32_t now_ms)
{
    if (!ui->up_active)
    {
        return;
    }

    /* Timeout duoc uu tien neu cham dung thoi diem het han. */
    if ((now_ms - ui->up_start_ms) >= ui->up_timeout_ms)
    {
        ui->up_active = false;
        ui->up_wait_release = false;
        ui->press_edge_latched = false;
        ui->up_result = UI_UP_RESULT_TIMEOUT;
        ui->visual_state = UI_STATE_IDLE;
        ui->last_led_update_ms = now_ms;
    }
    else
    {
        /*
         * Anti-Pre-Press:
         * Neu nut dang duoc giu tu truoc khi yeu cau UP,
         * phai nha nut hoan toan truoc khi chap nhan lan nhan moi.
         */
        if (ui->up_wait_release)
        {
            if ((!ui->debounced_pressed) &&
                (!ui->raw_candidate_pressed))
            {
                ui->up_wait_release = false;
                ui->press_edge_latched = false;
            }
        }

        if ((!ui->up_wait_release) && ui->press_edge_latched)
        {
            ui->up_active = false;
            ui->up_result = UI_UP_RESULT_GRANTED;

            /* Su kien nhan nay da duoc phien UP tieu thu. */
            ui->press_edge_latched = false;

            ui->visual_state = UI_STATE_PROCESSING;
            ui->last_led_update_ms = now_ms;
        }
    }
}


/* =========================================================
 * 4. LED FINITE STATE MACHINE
 * ========================================================= */

static void ui_manager_update_led(
    ui_manager_t *ui,
    uint32_t now_ms)
{
    uint32_t elapsed_ms;

    elapsed_ms = now_ms - ui->last_led_update_ms;

    switch (ui->visual_state)
    {
        case UI_STATE_IDLE:
            if (elapsed_ms >= UI_LED_IDLE_PERIOD_MS)
            {
                ui_manager_write_led(ui, !ui->led_state);
                ui->last_led_update_ms = now_ms;
            }
            break;

        case UI_STATE_WAIT_UP:
            if (elapsed_ms >= UI_LED_WAIT_UP_PERIOD_MS)
            {
                ui_manager_write_led(ui, !ui->led_state);
                ui->last_led_update_ms = now_ms;
            }
            break;

        case UI_STATE_PROCESSING:
            ui_manager_write_led(ui, true);
            break;

        case UI_STATE_WINK:
        {
            uint32_t intervals_elapsed;
            uint32_t toggles_remaining;
            uint32_t toggles_to_apply;

            intervals_elapsed = elapsed_ms / UI_WINK_TOGGLE_PERIOD_MS;
            toggles_remaining = (uint32_t)UI_WINK_TOGGLE_COUNT -
                                (uint32_t)ui->wink_toggle_count;

            if (intervals_elapsed > 0U)
            {
                if (intervals_elapsed < toggles_remaining)
                {
                    toggles_to_apply = intervals_elapsed;
                }
                else
                {
                    toggles_to_apply = toggles_remaining;
                }

                /* Chi can doi LED neu so lan dao la so le. */
                if ((toggles_to_apply % 2U) != 0U)
                {
                    ui_manager_write_led(ui, !ui->led_state);
                }

                ui->wink_toggle_count =
                    (uint8_t)((uint32_t)ui->wink_toggle_count +
                              toggles_to_apply);

                if (ui->wink_toggle_count >= UI_WINK_TOGGLE_COUNT)
                {
                    ui->wink_toggle_count = 0U;
                    ui->visual_state = UI_STATE_IDLE;
                    ui->last_led_update_ms = now_ms;
                }
                else
                {
                    ui->last_led_update_ms +=
                        (toggles_to_apply * UI_WINK_TOGGLE_PERIOD_MS);
                }
            }
            break;
        }

        default:
            ui->visual_state = UI_STATE_IDLE;
            ui->last_led_update_ms = now_ms;
            ui_manager_write_led(ui, false);
            break;
    }
}


/* =========================================================
 * 5. KHOI TAO UI MANAGER
 * ========================================================= */

app_err_t ui_manager_init(
    ui_manager_t *ui,
    const board_bsp_if_t *bsp)
{
    uint32_t now_ms;
    bool initial_button_state;

    if ((ui == NULL) ||
        (bsp == NULL) ||
        (bsp->get_time_ms == NULL) ||
        (bsp->led_set == NULL) ||
        (bsp->button_read_raw == NULL))
    {
        return APP_ERR_INVALID_PARAM;
    }

    now_ms = bsp->get_time_ms();
    initial_button_state = bsp->button_read_raw();

    ui->bsp = bsp;

    ui->visual_state = UI_STATE_IDLE;
    ui->led_state = false;
    ui->last_led_update_ms = now_ms;

    ui->last_button_sample_ms = now_ms;
    ui->raw_candidate_since_ms = now_ms;
    ui->raw_candidate_pressed = initial_button_state;
    ui->debounced_pressed = initial_button_state;
    ui->press_edge_latched = false;

    ui->wink_toggle_count = 0U;

    ui->up_active = false;
    ui->up_wait_release = false;
    ui->up_start_ms = 0U;
    ui->up_timeout_ms = UI_UP_DEFAULT_TIMEOUT_MS;
    ui->up_result = UI_UP_RESULT_IDLE;

    bsp->led_set(false);

    return APP_ERR_OK;
}


/* =========================================================
 * 6. HAM TASK CHINH
 * ========================================================= */

void ui_manager_task(ui_manager_t *ui)
{
    uint32_t now_ms;

    if (!ui_manager_context_is_valid(ui))
    {
        return;
    }

    now_ms = ui->bsp->get_time_ms();

    ui_manager_update_button(ui, now_ms);
    ui_manager_update_up(ui, now_ms);
    ui_manager_update_led(ui, now_ms);
}


/* =========================================================
 * 7. CAC API CONG KHAI
 * ========================================================= */

void ui_manager_trigger_wink(ui_manager_t *ui)
{
    if (!ui_manager_context_is_valid(ui))
    {
        return;
    }

    ui->visual_state = UI_STATE_WINK;
    ui->wink_toggle_count = 0U;
    ui->last_led_update_ms = ui->bsp->get_time_ms();
}


void ui_manager_set_processing(
    ui_manager_t *ui,
    bool processing)
{
    if (!ui_manager_context_is_valid(ui))
    {
        return;
    }

    if (processing)
    {
        ui->visual_state = UI_STATE_PROCESSING;
    }
    else if (ui->up_active)
    {
        ui->visual_state = UI_STATE_WAIT_UP;
    }
    else
    {
        ui->visual_state = UI_STATE_IDLE;
    }

    ui->last_led_update_ms = ui->bsp->get_time_ms();
}


void ui_manager_request_up_start(
    ui_manager_t *ui,
    uint32_t timeout_ms)
{
    uint32_t now_ms;
    bool raw_pressed;

    if (!ui_manager_context_is_valid(ui))
    {
        return;
    }

    now_ms = ui->bsp->get_time_ms();
    raw_pressed = ui->bsp->button_read_raw();

    ui->up_active = true;
    ui->up_start_ms = now_ms;
    ui->up_timeout_ms = (timeout_ms == 0U) ?
                        UI_UP_DEFAULT_TIMEOUT_MS : timeout_ms;

    /* Kiem tra ca trang thai da loc va tin hieu tho de chong nhan san. */
    ui->up_wait_release =
        (ui->debounced_pressed ||
         ui->raw_candidate_pressed ||
         raw_pressed);

    ui->press_edge_latched = false;
    ui->up_result = UI_UP_RESULT_PENDING;
    ui->visual_state = UI_STATE_WAIT_UP;
    ui->last_led_update_ms = now_ms;
}


ui_up_result_t ui_manager_request_up_poll(ui_manager_t *ui)
{
    if ((ui == NULL) || (ui->bsp == NULL))
    {
        return UI_UP_RESULT_IDLE;
    }

    return ui->up_result;
}


void ui_manager_request_up_cancel(ui_manager_t *ui)
{
    if (!ui_manager_context_is_valid(ui))
    {
        return;
    }

    if (ui->up_active)
    {
        ui->up_active = false;
        ui->up_wait_release = false;
        ui->press_edge_latched = false;
        ui->up_result = UI_UP_RESULT_CANCELED;
        ui->visual_state = UI_STATE_IDLE;
        ui->last_led_update_ms = ui->bsp->get_time_ms();
    }
}


bool ui_manager_is_button_pressed(const ui_manager_t *ui)
{
    bool pressed = false;

    if ((ui != NULL) && (ui->bsp != NULL))
    {
        pressed = ui->debounced_pressed;
    }

    return pressed;
}


bool ui_manager_consume_button_edge(ui_manager_t *ui)
{
    bool edge = false;

    if ((ui != NULL) && (ui->bsp != NULL))
    {
        edge = ui->press_edge_latched;
        ui->press_edge_latched = false;
    }

    return edge;
}

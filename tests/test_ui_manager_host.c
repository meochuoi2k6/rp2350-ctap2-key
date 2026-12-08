#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "ui_manager.h"

static uint32_t mock_now_ms;
static bool mock_button_pressed;
static bool mock_led_on;
static uint32_t mock_led_set_calls;

static uint32_t mock_get_time_ms(void)
{
    return mock_now_ms;
}

static void mock_led_set(bool on)
{
    mock_led_on = on;
    mock_led_set_calls++;
}

static bool mock_button_read_raw(void)
{
    return mock_button_pressed;
}

static const board_bsp_if_t mock_bsp = {
    NULL,
    mock_get_time_ms,
    NULL,
    mock_led_set,
    NULL,
    mock_button_read_raw
};

static void mock_reset(void)
{
    mock_now_ms = 0U;
    mock_button_pressed = false;
    mock_led_on = false;
    mock_led_set_calls = 0U;
}

static void advance_and_run(ui_manager_t *ui, uint32_t delta_ms)
{
    mock_now_ms += delta_ms;
    ui_manager_task(ui);
}

static void test_init_and_invalid_parameters(void)
{
    ui_manager_t ui;

    mock_reset();
    assert(ui_manager_init(NULL, &mock_bsp) == APP_ERR_INVALID_PARAM);
    assert(ui_manager_init(&ui, NULL) == APP_ERR_INVALID_PARAM);
    assert(ui_manager_init(&ui, &mock_bsp) == APP_ERR_OK);
    assert(ui.visual_state == UI_STATE_IDLE);
    assert(ui.up_result == UI_UP_RESULT_IDLE);
    assert(!mock_led_on);
    assert(mock_led_set_calls == 1U);
}

static void test_debounce_and_edge_latch(void)
{
    ui_manager_t ui;

    mock_reset();
    assert(ui_manager_init(&ui, &mock_bsp) == APP_ERR_OK);

    mock_button_pressed = true;
    advance_and_run(&ui, 10U);
    assert(!ui_manager_is_button_pressed(&ui));
    advance_and_run(&ui, 10U);
    assert(!ui_manager_is_button_pressed(&ui));
    advance_and_run(&ui, 10U);
    assert(ui_manager_is_button_pressed(&ui));
    assert(ui_manager_consume_button_edge(&ui));
    assert(!ui_manager_consume_button_edge(&ui));
}

static void test_short_bounce_is_rejected(void)
{
    ui_manager_t ui;

    mock_reset();
    assert(ui_manager_init(&ui, &mock_bsp) == APP_ERR_OK);

    mock_button_pressed = true;
    advance_and_run(&ui, 10U);
    mock_button_pressed = false;
    advance_and_run(&ui, 10U);
    advance_and_run(&ui, 10U);
    advance_and_run(&ui, 10U);

    assert(!ui_manager_is_button_pressed(&ui));
    assert(!ui_manager_consume_button_edge(&ui));
}

static void test_antiprepress_requires_release_and_new_press(void)
{
    ui_manager_t ui;

    mock_reset();
    assert(ui_manager_init(&ui, &mock_bsp) == APP_ERR_OK);

    mock_button_pressed = true;
    ui_manager_request_up_start(&ui, 15000U);
    assert(ui_manager_request_up_poll(&ui) == UI_UP_RESULT_PENDING);

    advance_and_run(&ui, 10U);
    advance_and_run(&ui, 10U);
    advance_and_run(&ui, 10U);
    assert(ui_manager_request_up_poll(&ui) == UI_UP_RESULT_PENDING);

    mock_button_pressed = false;
    advance_and_run(&ui, 10U);
    advance_and_run(&ui, 10U);
    advance_and_run(&ui, 10U);
    assert(ui_manager_request_up_poll(&ui) == UI_UP_RESULT_PENDING);

    mock_button_pressed = true;
    advance_and_run(&ui, 10U);
    advance_and_run(&ui, 10U);
    advance_and_run(&ui, 10U);
    assert(ui_manager_request_up_poll(&ui) == UI_UP_RESULT_GRANTED);
    assert(ui.visual_state == UI_STATE_PROCESSING);
    assert(!ui_manager_consume_button_edge(&ui));
}

static void test_up_timeout_and_cancel(void)
{
    ui_manager_t ui;

    mock_reset();
    assert(ui_manager_init(&ui, &mock_bsp) == APP_ERR_OK);

    ui_manager_request_up_start(&ui, 50U);
    advance_and_run(&ui, 49U);
    assert(ui_manager_request_up_poll(&ui) == UI_UP_RESULT_PENDING);
    advance_and_run(&ui, 1U);
    assert(ui_manager_request_up_poll(&ui) == UI_UP_RESULT_TIMEOUT);

    ui_manager_request_up_start(&ui, 100U);
    ui_manager_request_up_cancel(&ui);
    assert(ui_manager_request_up_poll(&ui) == UI_UP_RESULT_CANCELED);
}

static void test_idle_wait_and_processing_led(void)
{
    ui_manager_t ui;

    mock_reset();
    assert(ui_manager_init(&ui, &mock_bsp) == APP_ERR_OK);

    advance_and_run(&ui, 499U);
    assert(!mock_led_on);
    advance_and_run(&ui, 1U);
    assert(mock_led_on);
    advance_and_run(&ui, 500U);
    assert(!mock_led_on);

    ui_manager_request_up_start(&ui, 15000U);
    advance_and_run(&ui, 100U);
    assert(mock_led_on);

    ui_manager_set_processing(&ui, true);
    advance_and_run(&ui, 1U);
    assert(mock_led_on);

    ui_manager_set_processing(&ui, false);
    assert(ui.visual_state == UI_STATE_WAIT_UP);
}

static void test_wink_six_toggles_and_returns_to_idle(void)
{
    ui_manager_t ui;

    mock_reset();
    assert(ui_manager_init(&ui, &mock_bsp) == APP_ERR_OK);

    ui_manager_trigger_wink(&ui);
    advance_and_run(&ui, 100U);
    assert(mock_led_on);
    advance_and_run(&ui, 100U);
    assert(!mock_led_on);
    advance_and_run(&ui, 100U);
    advance_and_run(&ui, 100U);
    advance_and_run(&ui, 100U);
    advance_and_run(&ui, 100U);
    assert(ui.visual_state == UI_STATE_IDLE);
    assert(!mock_led_on);
}

static void test_wink_completes_after_delayed_task_call(void)
{
    ui_manager_t ui;

    mock_reset();
    assert(ui_manager_init(&ui, &mock_bsp) == APP_ERR_OK);

    ui_manager_trigger_wink(&ui);
    advance_and_run(&ui, UI_WINK_DURATION_MS);
    assert(ui.visual_state == UI_STATE_IDLE);
    assert(!mock_led_on);
}

int main(void)
{
    test_init_and_invalid_parameters();
    test_debounce_and_edge_latch();
    test_short_bounce_is_rejected();
    test_antiprepress_requires_release_and_new_press();
    test_up_timeout_and_cancel();
    test_idle_wait_and_processing_led();
    test_wink_six_toggles_and_returns_to_idle();
    test_wink_completes_after_delayed_task_call();

    puts("UI Manager host tests: 8/8 PASS");
    return 0;
}

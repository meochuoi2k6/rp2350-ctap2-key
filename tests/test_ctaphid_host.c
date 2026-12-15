#include "ctaphid.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define MOCK_QUEUE_CAPACITY (32U)
#define MOCK_TX_CAPACITY (64U)

typedef struct
{
    uint8_t reports[MOCK_QUEUE_CAPACITY][CTAPHID_REPORT_SIZE];
    uint8_t head;
    uint8_t tail;
    uint8_t count;
    uint8_t tx_reports[MOCK_TX_CAPACITY][CTAPHID_REPORT_SIZE];
    uint8_t tx_count;
} mock_usb_t;

static mock_usb_t mock_usb;
static uint32_t mock_now_ms;
static ui_up_result_t mock_up_result;
static uint32_t mock_up_start_calls;
static uint32_t mock_up_cancel_calls;
static uint32_t mock_wink_calls;
static uint32_t mock_cbor_calls;

static bool mock_usb_is_tx_ready(void)
{
    return (mock_usb.tx_count < MOCK_TX_CAPACITY);
}

static app_err_t mock_usb_send_report(const uint8_t report_64b[USB_HID_REPORT_SIZE])
{
    if ((report_64b == NULL) || (mock_usb.tx_count >= MOCK_TX_CAPACITY))
    {
        return APP_ERR_OVERFLOW;
    }

    (void)memcpy(mock_usb.tx_reports[mock_usb.tx_count], report_64b, CTAPHID_REPORT_SIZE);
    mock_usb.tx_count = (uint8_t)(mock_usb.tx_count + 1U);
    return APP_ERR_OK;
}

static bool mock_usb_receive_report(uint8_t out_report_64b[USB_HID_REPORT_SIZE])
{
    bool received = false;

    if ((out_report_64b != NULL) && (mock_usb.count > 0U))
    {
        (void)memcpy(out_report_64b, mock_usb.reports[mock_usb.tail], CTAPHID_REPORT_SIZE);
        mock_usb.tail = (uint8_t)((mock_usb.tail + 1U) % MOCK_QUEUE_CAPACITY);
        mock_usb.count = (uint8_t)(mock_usb.count - 1U);
        received = true;
    }

    return received;
}

static uint32_t mock_bsp_get_time_ms(void)
{
    return mock_now_ms;
}

static const usb_hid_if_t mock_usb_if = {
    .is_tx_ready = mock_usb_is_tx_ready,
    .send_report = mock_usb_send_report,
    .receive_report = mock_usb_receive_report
};

static const board_bsp_if_t mock_bsp_if = {
    .init = NULL,
    .get_time_ms = mock_bsp_get_time_ms,
    .get_time_us = NULL,
    .led_set = NULL,
    .led_toggle = NULL,
    .button_read_raw = NULL
};

void ui_manager_trigger_wink(ui_manager_t *ui)
{
    (void)ui;
    mock_wink_calls++;
}

void ui_manager_request_up_start(ui_manager_t *ui, uint32_t timeout_ms)
{
    (void)ui;
    (void)timeout_ms;
    mock_up_start_calls++;
    mock_up_result = UI_UP_RESULT_PENDING;
}

ui_up_result_t ui_manager_request_up_poll(ui_manager_t *ui)
{
    (void)ui;
    return mock_up_result;
}

void ui_manager_request_up_cancel(ui_manager_t *ui)
{
    (void)ui;
    mock_up_cancel_calls++;
    mock_up_result = UI_UP_RESULT_CANCELED;
}

static app_err_t mock_cbor_handler(
    void *handler_context,
    const uint8_t *request,
    uint16_t request_len,
    bool user_presence_granted,
    uint8_t *response,
    uint16_t *response_len,
    bool *out_need_up)
{
    (void)handler_context;
    (void)request;
    (void)request_len;
    mock_cbor_calls++;

    if ((response == NULL) || (response_len == NULL) || (out_need_up == NULL))
    {
        return APP_ERR_INVALID_PARAM;
    }

    if (!user_presence_granted)
    {
        *response_len = 0U;
        *out_need_up = true;
    }
    else
    {
        response[0] = 0x00U;
        response[1] = 0xA5U;
        *response_len = 2U;
        *out_need_up = false;
    }

    return APP_ERR_OK;
}

static void mock_reset(void)
{
    (void)memset(&mock_usb, 0, sizeof(mock_usb));
    mock_now_ms = 0U;
    mock_up_result = UI_UP_RESULT_IDLE;
    mock_up_start_calls = 0U;
    mock_up_cancel_calls = 0U;
    mock_wink_calls = 0U;
    mock_cbor_calls = 0U;
}

static void mock_queue_report(const uint8_t report[CTAPHID_REPORT_SIZE])
{
    assert(mock_usb.count < MOCK_QUEUE_CAPACITY);
    (void)memcpy(mock_usb.reports[mock_usb.head], report, CTAPHID_REPORT_SIZE);
    mock_usb.head = (uint8_t)((mock_usb.head + 1U) % MOCK_QUEUE_CAPACITY);
    mock_usb.count = (uint8_t)(mock_usb.count + 1U);
}

static void write_u32_be(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)((value >> 24U) & 0xFFU);
    data[1] = (uint8_t)((value >> 16U) & 0xFFU);
    data[2] = (uint8_t)((value >> 8U) & 0xFFU);
    data[3] = (uint8_t)(value & 0xFFU);
}

static uint32_t read_u32_be(const uint8_t *data)
{
    return ((uint32_t)data[0] << 24U) |
           ((uint32_t)data[1] << 16U) |
           ((uint32_t)data[2] << 8U) |
           (uint32_t)data[3];
}

static void make_init_report(
    uint8_t report[CTAPHID_REPORT_SIZE],
    uint32_t cid,
    uint8_t cmd,
    uint16_t byte_count,
    const uint8_t *payload,
    uint16_t payload_len)
{
    (void)memset(report, 0, CTAPHID_REPORT_SIZE);
    write_u32_be(report, cid);
    report[4] = cmd;
    report[5] = (uint8_t)((byte_count >> 8U) & 0xFFU);
    report[6] = (uint8_t)(byte_count & 0xFFU);

    if ((payload != NULL) && (payload_len > 0U))
    {
        (void)memcpy(&report[7], payload, (size_t)payload_len);
    }
}

static void make_cont_report(
    uint8_t report[CTAPHID_REPORT_SIZE],
    uint32_t cid,
    uint8_t sequence,
    const uint8_t *payload,
    uint16_t payload_len)
{
    (void)memset(report, 0, CTAPHID_REPORT_SIZE);
    write_u32_be(report, cid);
    report[4] = sequence;

    if ((payload != NULL) && (payload_len > 0U))
    {
        (void)memcpy(&report[5], payload, (size_t)payload_len);
    }
}

static void setup_context(ctaphid_ctx_t *ctx)
{
    const app_err_t result = ctaphid_init(
        ctx,
        &mock_usb_if,
        &mock_bsp_if,
        NULL,
        mock_cbor_handler,
        NULL);
    assert(result == APP_ERR_INVALID_PARAM);

    /* CTAPHID requires a non-NULL UI context; a zeroed mock object is sufficient. */
    {
        static ui_manager_t mock_ui;
        const app_err_t valid_result = ctaphid_init(
            ctx,
            &mock_usb_if,
            &mock_bsp_if,
            &mock_ui,
            mock_cbor_handler,
            NULL);
        assert(valid_result == APP_ERR_OK);
    }
}

static void test_init_command(void)
{
    ctaphid_ctx_t ctx;
    uint8_t report[CTAPHID_REPORT_SIZE];
    uint8_t nonce[CTAPHID_INIT_NONCE_SIZE] = {
        0x10U, 0x20U, 0x30U, 0x40U, 0x50U, 0x60U, 0x70U, 0x80U
    };

    mock_reset();
    setup_context(&ctx);
    make_init_report(report, (uint32_t)CTAPHID_BROADCAST_CID,
                     (uint8_t)CTAPHID_CMD_INIT, 8U, nonce, 8U);
    mock_queue_report(report);
    ctaphid_task(&ctx);

    assert(mock_usb.tx_count == 1U);
    assert(read_u32_be(mock_usb.tx_reports[0]) == (uint32_t)CTAPHID_BROADCAST_CID);
    assert(mock_usb.tx_reports[0][4] == (uint8_t)CTAPHID_CMD_INIT);
    assert(mock_usb.tx_reports[0][5] == 0U);
    assert(mock_usb.tx_reports[0][6] == CTAPHID_INIT_RESPONSE_SIZE);
    assert(memcmp(&mock_usb.tx_reports[0][7], nonce, 8U) == 0);
    assert(read_u32_be(&mock_usb.tx_reports[0][15]) != 0U);
    assert(mock_usb.tx_reports[0][19] == 2U);
    assert(mock_usb.tx_reports[0][20] == 1U);
    assert(mock_usb.tx_reports[0][21] == 0U);
    assert(mock_usb.tx_reports[0][22] == 0U);
    assert(mock_usb.tx_reports[0][23] == 0x05U);
}

static void test_ping_200_byte_fragmentation(void)
{
    ctaphid_ctx_t ctx;
    uint8_t report[CTAPHID_REPORT_SIZE];
    uint8_t payload[200];
    uint8_t reconstructed[200];
    uint16_t offset;
    uint8_t index;
    uint16_t count;

    mock_reset();
    setup_context(&ctx);

    for (index = 0U; index < 200U; index++)
    {
        payload[index] = index;
    }

    make_init_report(report, 0x12345678UL, (uint8_t)CTAPHID_CMD_PING,
                     200U, payload, (uint16_t)CTAPHID_INIT_DATA_SIZE);
    mock_queue_report(report);
    ctaphid_task(&ctx);

    offset = (uint16_t)CTAPHID_INIT_DATA_SIZE;
    for (index = 0U; index < 3U; index++)
    {
        count = (uint16_t)(200U - offset);
        if (count > CTAPHID_CONT_DATA_SIZE)
        {
            count = (uint16_t)CTAPHID_CONT_DATA_SIZE;
        }
        make_cont_report(report, 0x12345678UL, index, &payload[offset], count);
        mock_queue_report(report);
        ctaphid_task(&ctx);
        offset = (uint16_t)(offset + count);
    }

    while (ctx.tx_active)
    {
        ctaphid_task(&ctx);
    }

    assert(mock_usb.tx_count == 4U);
    assert(mock_usb.tx_reports[0][4] == (uint8_t)CTAPHID_CMD_PING);
    assert(mock_usb.tx_reports[0][5] == 0U);
    assert(mock_usb.tx_reports[0][6] == 200U);

    offset = 0U;
    count = (uint16_t)CTAPHID_INIT_DATA_SIZE;
    (void)memcpy(&reconstructed[offset], &mock_usb.tx_reports[0][7], (size_t)count);
    offset = (uint16_t)(offset + count);

    for (index = 1U; index < 4U; index++)
    {
        count = (uint16_t)(200U - offset);
        if (count > CTAPHID_CONT_DATA_SIZE)
        {
            count = (uint16_t)CTAPHID_CONT_DATA_SIZE;
        }
        assert(mock_usb.tx_reports[index][4] == (uint8_t)(index - 1U));
        (void)memcpy(&reconstructed[offset], &mock_usb.tx_reports[index][5], (size_t)count);
        offset = (uint16_t)(offset + count);
    }

    assert(offset == 200U);
    assert(memcmp(payload, reconstructed, 200U) == 0);
}

static void test_channel_locking(void)
{
    ctaphid_ctx_t ctx;
    uint8_t report[CTAPHID_REPORT_SIZE];
    uint8_t first_payload[200];
    uint8_t other_payload[1] = { 0x55U };
    uint8_t sequence;
    uint16_t offset;
    uint16_t count;

    mock_reset();
    setup_context(&ctx);
    (void)memset(first_payload, 0xA5, sizeof(first_payload));

    make_init_report(report, 1U, (uint8_t)CTAPHID_CMD_PING,
                     200U, first_payload, 57U);
    mock_queue_report(report);
    ctaphid_task(&ctx);
    assert(ctx.state == CTAPHID_STATE_REASSEMBLING);

    make_init_report(report, 2U, (uint8_t)CTAPHID_CMD_PING,
                     1U, other_payload, 1U);
    mock_queue_report(report);
    ctaphid_task(&ctx);

    assert(mock_usb.tx_count == 1U);
    assert(read_u32_be(mock_usb.tx_reports[0]) == 2U);
    assert(mock_usb.tx_reports[0][4] == (uint8_t)CTAPHID_CMD_ERROR);
    assert(mock_usb.tx_reports[0][7] == (uint8_t)CTAPHID_ERR_CHANNEL_BUSY);
    assert(ctx.state == CTAPHID_STATE_REASSEMBLING);

    offset = 57U;
    for (sequence = 0U; sequence < 3U; sequence++)
    {
        count = (uint16_t)(200U - offset);
        if (count > 59U)
        {
            count = 59U;
        }
        make_cont_report(report, 1U, sequence, &first_payload[offset], count);
        mock_queue_report(report);
        ctaphid_task(&ctx);
        offset = (uint16_t)(offset + count);
    }

    while (ctx.tx_active)
    {
        ctaphid_task(&ctx);
    }

    assert(ctx.state == CTAPHID_STATE_IDLE);
}

static void test_reassembly_timeout(void)
{
    ctaphid_ctx_t ctx;
    uint8_t report[CTAPHID_REPORT_SIZE];
    uint8_t payload[200];

    mock_reset();
    setup_context(&ctx);
    (void)memset(payload, 0x5A, sizeof(payload));

    make_init_report(report, 3U, (uint8_t)CTAPHID_CMD_PING,
                     200U, payload, 57U);
    mock_queue_report(report);
    ctaphid_task(&ctx);
    assert(ctx.state == CTAPHID_STATE_REASSEMBLING);

    mock_now_ms = CTAPHID_REASSEMBLY_TIMEOUT_MS + 1U;
    ctaphid_task(&ctx);

    assert(ctx.state == CTAPHID_STATE_IDLE);
    assert(mock_usb.tx_count == 1U);
    assert(mock_usb.tx_reports[0][4] == (uint8_t)CTAPHID_CMD_ERROR);
    assert(mock_usb.tx_reports[0][7] == (uint8_t)CTAPHID_ERR_MSG_TIMEOUT);
}

static void test_keepalive_while_waiting_up(void)
{
    ctaphid_ctx_t ctx;
    uint8_t report[CTAPHID_REPORT_SIZE];
    uint8_t cbor_request[1] = { 0x01U };
    uint8_t index;

    mock_reset();
    setup_context(&ctx);
    make_init_report(report, 9U, (uint8_t)CTAPHID_CMD_CBOR,
                     1U, cbor_request, 1U);
    mock_queue_report(report);
    ctaphid_task(&ctx);

    assert(ctx.state == CTAPHID_STATE_WAITING_UP);
    assert(mock_up_start_calls == 1U);

    for (index = 1U; index <= 3U; index++)
    {
        mock_now_ms = (uint32_t)index * CTAPHID_KEEPALIVE_PERIOD_MS;
        ctaphid_task(&ctx);
    }

    assert(mock_usb.tx_count == 3U);
    for (index = 0U; index < 3U; index++)
    {
        assert(mock_usb.tx_reports[index][4] == (uint8_t)CTAPHID_CMD_KEEPALIVE);
        assert(mock_usb.tx_reports[index][7] == (uint8_t)CTAPHID_KEEPALIVE_UP_NEEDED);
    }

    mock_up_result = UI_UP_RESULT_GRANTED;
    mock_now_ms += 1U;
    ctaphid_task(&ctx);

    assert(mock_cbor_calls == 2U);
    assert(ctx.state == CTAPHID_STATE_IDLE);
    assert(mock_usb.tx_reports[3][4] == (uint8_t)CTAPHID_CMD_CBOR);
    assert(mock_usb.tx_reports[3][7] == 0x00U);
}

static void test_cancel_during_waiting_up(void)
{
    ctaphid_ctx_t ctx;
    uint8_t report[CTAPHID_REPORT_SIZE];
    uint8_t cbor_request[1] = { 0x01U };

    mock_reset();
    setup_context(&ctx);
    make_init_report(report, 10U, (uint8_t)CTAPHID_CMD_CBOR,
                     1U, cbor_request, 1U);
    mock_queue_report(report);
    ctaphid_task(&ctx);
    assert(ctx.state == CTAPHID_STATE_WAITING_UP);

    make_init_report(report, 10U, (uint8_t)CTAPHID_CMD_CANCEL, 0U, NULL, 0U);
    mock_queue_report(report);
    ctaphid_task(&ctx);

    assert(mock_up_cancel_calls == 1U);
    assert(ctx.state == CTAPHID_STATE_IDLE);
    assert(mock_usb.tx_reports[mock_usb.tx_count - 1U][4] == (uint8_t)CTAPHID_CMD_CBOR);
    assert(mock_usb.tx_reports[mock_usb.tx_count - 1U][7] == 0x2DU);
}

static void test_wink_command(void)
{
    ctaphid_ctx_t ctx;
    uint8_t report[CTAPHID_REPORT_SIZE];

    mock_reset();
    setup_context(&ctx);
    make_init_report(report, 11U, (uint8_t)CTAPHID_CMD_WINK, 0U, NULL, 0U);
    mock_queue_report(report);
    ctaphid_task(&ctx);

    assert(mock_wink_calls == 1U);
    assert(mock_usb.tx_count == 1U);
    assert(mock_usb.tx_reports[0][4] == (uint8_t)CTAPHID_CMD_WINK);
    assert(mock_usb.tx_reports[0][5] == 0U);
    assert(mock_usb.tx_reports[0][6] == 0U);
}

int main(void)
{
    test_init_command();
    test_ping_200_byte_fragmentation();
    test_channel_locking();
    test_reassembly_timeout();
    test_keepalive_while_waiting_up();
    test_cancel_during_waiting_up();
    test_wink_command();

    (void)printf("CTAPHID host tests: 7/7 PASS\n");
    return 0;
}

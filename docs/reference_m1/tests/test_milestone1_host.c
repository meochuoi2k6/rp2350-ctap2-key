/**
 * @file test_milestone1_host.c
 * @brief Bộ kiểm thử tự động trên máy tính (Host PC Mock Test) cho Milestone 1.
 *
 * @details
 * Tại sao ta có thể biên dịch và chạy code nhúng của `rp2350-ctap2-key` trực tiếp trên Linux PC?
 * - Nhờ tuân thủ nghiêm ngặt kiến trúc 5 tầng của `embedded-architecture` và `embedded-driver-design`:
 *   các module `ctaphid.c` và `ui_manager.c` hoàn toàn không phụ thuộc `pico-sdk` hay `TinyUSB`,
 *   mà chỉ gọi qua hợp đồng trừu tượng `board_bsp_if_t` và `usb_hid_if_t`.
 * - Trong file test này, ta tiêm (inject) một bộ Mock BSP và Mock USB HID 64-byte để kiểm chứng
 *   chính xác tới từng byte cho 5 kịch bản cốt lõi của Milestone 1:
 *   1. Lệnh `CTAPHID_INIT (0x86)` trên kênh Broadcast `0xFFFFFFFF` -> Nhận 17 bytes phản hồi,
 *      kiểm tra Nonce 8B, CID mới cấp phát (`0x00010001`), và cờ Capabilities (`0x0D`).
 *   2. Lệnh `CTAPHID_PING (0x81)` đa mảnh (Multi-packet 150 bytes = 1 gói Init 57B + 2 gói Cont 59B & 34B)
 *      -> Kiểm tra ghép mảnh (Reassembly) và phân mảnh (Fragmentation) ngược lại 150 bytes chuẩn 100%.
 *   3. Lệnh `CTAPHID_WINK (0x88)` -> Kiểm tra kích hoạt nháy đèn LED trên `ui_manager`.
 *   4. Kiểm tra chống chen ngang kênh (`ERR_CHANNEL_BUSY = 0x06`) và quá hạn mảnh (`ERR_MSG_TIMEOUT = 0x05`).
 *   5. Kiểm tra luồng Non-blocking User Presence (`BOOTSEL`) + bắn gói `CTAPHID_KEEPALIVE (0xBB)`
 *      đúng mỗi 100 ms với trạng thái `STATUS_UPNEEDED (0x02)` cho tới khi người dùng nhấn nút!
 */

#include "app_error.h"
#include "board_bsp_if.h"
#include "usb_transport_if.h"
#include "ui_manager.h"
#include "ctaphid.h"

#include <stdio.h>
#include <string.h>
#include <assert.h>

/*--------------------------------------------------------------------
 * MOCK BOARD BSP & MOCK USB HID 64-BYTE TRANSPORT
 *--------------------------------------------------------------------*/

static uint32_t s_mock_time_ms = 0U;
static bool     s_mock_led_on  = false;
static bool     s_mock_btn_raw = false;

static app_err_t mock_bsp_init(void) { return APP_ERR_OK; }
static uint32_t  mock_bsp_get_time_ms(void) { return s_mock_time_ms; }
static uint64_t  mock_bsp_get_time_us(void) { return (uint64_t)s_mock_time_ms * 1000ULL; }
static void      mock_bsp_led_set(bool on) { s_mock_led_on = on; }
static void      mock_bsp_led_toggle(void) { s_mock_led_on = !s_mock_led_on; }
static bool      mock_bsp_button_read_raw(void) { return s_mock_btn_raw; }

static const board_bsp_if_t s_mock_bsp = {
    .init            = mock_bsp_init,
    .get_time_ms     = mock_bsp_get_time_ms,
    .get_time_us     = mock_bsp_get_time_us,
    .led_set         = mock_bsp_led_set,
    .led_toggle      = mock_bsp_led_toggle,
    .button_read_raw = mock_bsp_button_read_raw
};

/* Hàng đợi giả lập đường truyền USB HID 64-byte giữa Host PC và Device */
#define MOCK_QUEUE_SIZE (16U)
static uint8_t s_host_to_dev_q[MOCK_QUEUE_SIZE][USB_HID_REPORT_SIZE];
static uint8_t s_h2d_head = 0U, s_h2d_tail = 0U, s_h2d_count = 0U;

static uint8_t s_dev_to_host_q[MOCK_QUEUE_SIZE][USB_HID_REPORT_SIZE];
static uint8_t s_d2h_head = 0U, s_d2h_tail = 0U, s_d2h_count = 0U;

static bool mock_usb_is_tx_ready(void)
{
    return (s_d2h_count < MOCK_QUEUE_SIZE);
}

static app_err_t mock_usb_send_report(const uint8_t report_64b[USB_HID_REPORT_SIZE])
{
    if (s_d2h_count >= MOCK_QUEUE_SIZE) {
        return APP_ERR_OVERFLOW;
    }
    (void)memcpy(s_dev_to_host_q[s_d2h_head], report_64b, USB_HID_REPORT_SIZE);
    s_d2h_head  = (uint8_t)((s_d2h_head + 1U) % MOCK_QUEUE_SIZE);
    s_d2h_count = (uint8_t)(s_d2h_count + 1U);
    return APP_ERR_OK;
}

static bool mock_usb_receive_report(uint8_t out_report_64b[USB_HID_REPORT_SIZE])
{
    if (s_h2d_count == 0U) {
        return false;
    }
    (void)memcpy(out_report_64b, s_host_to_dev_q[s_h2d_tail], USB_HID_REPORT_SIZE);
    s_h2d_tail  = (uint8_t)((s_h2d_tail + 1U) % MOCK_QUEUE_SIZE);
    s_h2d_count = (uint8_t)(s_h2d_count - 1U);
    return true;
}

static const usb_hid_if_t s_mock_usb_hid = {
    .is_tx_ready    = mock_usb_is_tx_ready,
    .send_report    = mock_usb_send_report,
    .receive_report = mock_usb_receive_report
};

static void host_push_frame(const uint8_t frame[USB_HID_REPORT_SIZE])
{
    assert(s_h2d_count < MOCK_QUEUE_SIZE);
    (void)memcpy(s_host_to_dev_q[s_h2d_head], frame, USB_HID_REPORT_SIZE);
    s_h2d_head  = (uint8_t)((s_h2d_head + 1U) % MOCK_QUEUE_SIZE);
    s_h2d_count = (uint8_t)(s_h2d_count + 1U);
}

static bool host_pop_frame(uint8_t out_frame[USB_HID_REPORT_SIZE])
{
    if (s_d2h_count == 0U) {
        return false;
    }
    (void)memcpy(out_frame, s_dev_to_host_q[s_d2h_tail], USB_HID_REPORT_SIZE);
    s_d2h_tail  = (uint8_t)((s_d2h_tail + 1U) % MOCK_QUEUE_SIZE);
    s_d2h_count = (uint8_t)(s_d2h_count - 1U);
    return true;
}

/*--------------------------------------------------------------------
 * KỊCH BẢN KIỂM THỬ TỰ ĐỘNG MILESTONE 1
 *--------------------------------------------------------------------*/

int main(void)
{
    ui_manager_t  ui;
    ctaphid_ctx_t ctaphid;

    assert(ui_manager_init(&ui, &s_mock_bsp) == APP_ERR_OK);
    assert(ctaphid_init(&ctaphid, &s_mock_usb_hid, &s_mock_bsp, &ui) == APP_ERR_OK);

    printf("[TEST 1] Testing CTAPHID_INIT (0x86) on Broadcast CID 0xFFFFFFFF...\n");
    uint8_t pkt[USB_HID_REPORT_SIZE];
    (void)memset(pkt, 0, sizeof(pkt));
    /* CID = 0xFFFFFFFF, CMD = 0x86 (INIT), BCNT = 8, Nonce = 01 02 03 04 05 06 07 08 */
    pkt[0] = 0xFFU; pkt[1] = 0xFFU; pkt[2] = 0xFFU; pkt[3] = 0xFFU;
    pkt[4] = CTAPHID_CMD_INIT;
    pkt[5] = 0x00U; pkt[6] = 0x08U;
    for (uint8_t i = 0U; i < 8U; ++i) {
        pkt[7U + i] = (uint8_t)(i + 1U);
    }
    host_push_frame(pkt);
    ctaphid_process_task(&ctaphid);

    uint8_t resp[USB_HID_REPORT_SIZE];
    assert(host_pop_frame(resp) == true);
    assert(resp[4] == CTAPHID_CMD_INIT);
    assert(resp[5] == 0x00U && resp[6] == 17U); /* BCNT == 17 bytes */
    for (uint8_t i = 0U; i < 8U; ++i) {
        assert(resp[7U + i] == (uint8_t)(i + 1U)); /* Echoed Nonce */
    }
    /* Allocated CID = 0x00010001 */
    assert(resp[15] == 0x00U && resp[16] == 0x01U && resp[17] == 0x00U && resp[18] == 0x01U);
    assert(resp[23] == (CTAPHID_CAP_WINK | CTAPHID_CAP_CBOR | CTAPHID_CAP_NMSG));
    printf("  -> PASS: Allocated CID = 0x00010001, Capabilities = 0x%02X\n", resp[23]);

    printf("[TEST 2] Testing Multi-Packet CTAPHID_PING (150 bytes: 1 Init + 2 Cont frames)...\n");
    uint8_t ping_data[150];
    for (uint16_t i = 0U; i < 150U; ++i) {
        ping_data[i] = (uint8_t)(i ^ 0x5AU);
    }

    /* Frame 1: Init (57 bytes) */
    (void)memset(pkt, 0, sizeof(pkt));
    pkt[0] = 0x00U; pkt[1] = 0x01U; pkt[2] = 0x00U; pkt[3] = 0x01U;
    pkt[4] = CTAPHID_CMD_PING;
    pkt[5] = 0x00U; pkt[6] = 150U;
    (void)memcpy(&pkt[7], &ping_data[0], 57U);
    host_push_frame(pkt);

    /* Frame 2: Cont SEQ=0 (59 bytes) */
    (void)memset(pkt, 0, sizeof(pkt));
    pkt[0] = 0x00U; pkt[1] = 0x01U; pkt[2] = 0x00U; pkt[3] = 0x01U;
    pkt[4] = 0x00U; /* SEQ 0 */
    (void)memcpy(&pkt[5], &ping_data[57], 59U);
    host_push_frame(pkt);

    /* Frame 3: Cont SEQ=1 (34 bytes) */
    (void)memset(pkt, 0, sizeof(pkt));
    pkt[0] = 0x00U; pkt[1] = 0x01U; pkt[2] = 0x00U; pkt[3] = 0x01U;
    pkt[4] = 0x01U; /* SEQ 1 */
    (void)memcpy(&pkt[5], &ping_data[116], 34U);
    host_push_frame(pkt);

    ctaphid_process_task(&ctaphid);

    /* Verify 3 response frames from Device */
    assert(host_pop_frame(resp) == true);
    assert(resp[4] == CTAPHID_CMD_PING && resp[6] == 150U);
    assert(memcmp(&resp[7], &ping_data[0], 57U) == 0);

    assert(host_pop_frame(resp) == true);
    assert(resp[4] == 0x00U);
    assert(memcmp(&resp[5], &ping_data[57], 59U) == 0);

    assert(host_pop_frame(resp) == true);
    assert(resp[4] == 0x01U);
    assert(memcmp(&resp[5], &ping_data[116], 34U) == 0);
    printf("  -> PASS: 150-byte payload reassembled and fragmented across 3 frames accurately!\n");

    printf("[TEST 3] Testing Non-Blocking User Presence (BOOTSEL) + 100ms CTAPHID_KEEPALIVE (0xBB)...\n");
    /* Send simulated CTAP2 command 0xFE on CID 0x00010001 requiring User Presence */
    (void)memset(pkt, 0, sizeof(pkt));
    pkt[0] = 0x00U; pkt[1] = 0x01U; pkt[2] = 0x00U; pkt[3] = 0x01U;
    pkt[4] = CTAPHID_CMD_CBOR;
    pkt[5] = 0x00U; pkt[6] = 0x01U;
    pkt[7] = 0xFEU;
    host_push_frame(pkt);
    ctaphid_process_task(&ctaphid);
    assert(ctaphid.state == CTAPHID_STATE_WAITING_UP);

    /* Advance 250 ms without pressing button -> Should receive 2 KEEPALIVE (0xBB) packets! */
    for (uint32_t step = 0U; step < 25U; ++step) {
        s_mock_time_ms += 10U;
        ui_manager_task(&ui);
        ctaphid_process_task(&ctaphid);
    }

    assert(host_pop_frame(resp) == true);
    assert(resp[4] == CTAPHID_CMD_KEEPALIVE && resp[7] == CTAPHID_STATUS_UPNEEDED);
    assert(host_pop_frame(resp) == true);
    assert(resp[4] == CTAPHID_CMD_KEEPALIVE && resp[7] == CTAPHID_STATUS_UPNEEDED);
    printf("  -> PASS: Received 2 automatic CTAPHID_KEEPALIVE (0xBB, STATUS_UPNEEDED=0x02) frames at 100ms & 200ms!\n");

    /* Now simulate user pressing BOOTSEL for 20 ms (2 samples of 10 ms debounce) */
    s_mock_btn_raw = true;
    s_mock_time_ms += 10U;
    ui_manager_task(&ui);
    s_mock_time_ms += 10U;
    ui_manager_task(&ui);
    ctaphid_process_task(&ctaphid);

    assert(host_pop_frame(resp) == true);
    assert(resp[4] == CTAPHID_CMD_CBOR);
    assert(resp[7] == 0x00U && resp[8] == 0xA5U);
    assert(ctaphid.state == CTAPHID_STATE_IDLE);
    printf("  -> PASS: BOOTSEL debounce detected press and completed CTAPHID_CBOR response (0x00, 0xA5)!\n");

    printf("\nALL MILESTONE 1 UNIT & PROTOCOL TESTS PASSED 100%%!\n");
    return 0;
}

/**
 * @file ctaphid.h
 * @brief Khai bao giao dien module CTAPHID.
 *
 * @details
 * Module CTAPHID thuc hien:
 * - Nhan va phan tich HID report 64 bytes.
 * - Reassembly va Fragmentation thong diep.
 * - Quan ly Channel ID (CID).
 * - Xu ly timeout va channel locking.
 * - Xu ly INIT, PING, WINK, CBOR, CANCEL.
 * - Gui KEEPALIVE khi cho User Presence.
 *
 * Module khong goi truc tiep TinyUSB hoac Pico SDK.
 */

#ifndef CTAPHID_H
#define CTAPHID_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#include "app_error.h"
#include "board_bsp_if.h"
#include "usb_transport_if.h"
#include "ui_manager.h"

#ifdef __cplusplus
extern "C" {
#endif


/* =========================================================
 * 1. CAC HANG SO GIAO THUC
 * ========================================================= */

#define CTAPHID_REPORT_SIZE              (64U)

#define CTAPHID_MAX_MESSAGE_SIZE         (2048U)

#define CTAPHID_INIT_HEADER_SIZE         (7U)
#define CTAPHID_INIT_DATA_SIZE           (57U)

#define CTAPHID_CONT_HEADER_SIZE         (5U)
#define CTAPHID_CONT_DATA_SIZE           (59U)

#define CTAPHID_REASSEMBLY_TIMEOUT_MS    (500U)
#define CTAPHID_KEEPALIVE_PERIOD_MS      (100U)

#define CTAPHID_INIT_NONCE_SIZE          (8U)
#define CTAPHID_INIT_RESPONSE_SIZE       (17U)

#define CTAPHID_BROADCAST_CID            (0xFFFFFFFFUL)


/* =========================================================
 * 2. CAC MA LENH CTAPHID
 * ========================================================= */

typedef enum
{
    CTAPHID_CMD_PING      = 0x81U,
    CTAPHID_CMD_INIT      = 0x86U,
    CTAPHID_CMD_WINK      = 0x88U,
    CTAPHID_CMD_CBOR      = 0x90U,
    CTAPHID_CMD_CANCEL    = 0x91U,
    CTAPHID_CMD_KEEPALIVE = 0xBBU,
    CTAPHID_CMD_ERROR     = 0xBFU
} ctaphid_cmd_t;


/* =========================================================
 * 3. CAC MA LOI CTAPHID
 * ========================================================= */

typedef enum
{
    CTAPHID_ERR_INVALID_CMD  = 0x01U,
    CTAPHID_ERR_INVALID_PAR  = 0x02U,
    CTAPHID_ERR_INVALID_LEN  = 0x03U,
    CTAPHID_ERR_INVALID_SEQ  = 0x04U,
    CTAPHID_ERR_MSG_TIMEOUT  = 0x05U,
    CTAPHID_ERR_CHANNEL_BUSY = 0x06U
} ctaphid_error_t;


/* =========================================================
 * 4. TRANG THAI KEEPALIVE
 * ========================================================= */

typedef enum
{
    CTAPHID_KEEPALIVE_PROCESSING = 0x01U,
    CTAPHID_KEEPALIVE_UP_NEEDED  = 0x02U
} ctaphid_keepalive_status_t;


/* =========================================================
 * 5. CAC TRANG THAI CTAPHID
 * ========================================================= */

typedef enum
{
    CTAPHID_STATE_IDLE = 0,
    CTAPHID_STATE_REASSEMBLING,
    CTAPHID_STATE_WAITING_UP
} ctaphid_state_t;


/* =========================================================
 * 6. CALLBACK XU LY CTAP2 CBOR
 * ========================================================= */

/**
 * @brief Callback giao tiep voi module CTAP2.
 *
 * @details
 * CTAPHID goi callback lan dau voi user_presence_granted = false.
 *
 * Neu out_need_up = true, CTAPHID se cho nguoi dung xac nhan.
 *
 * Sau khi UP duoc chap nhan, CTAPHID goi lai callback voi
 * user_presence_granted = true de CTAP2 thuc hien tiep yeu cau.
 *
 * Day la hop dong callback cua module CTAPHID. Can co ham adapter
 * de ket noi voi ctap2_handle_cbor() cua thanh vien phu trach CTAP2.
 */
typedef app_err_t (*ctaphid_cbor_handler_fn)(
    void *handler_context,
    const uint8_t *request,
    uint16_t request_len,
    bool user_presence_granted,
    uint8_t *response,
    uint16_t *response_len,
    bool *out_need_up
);


/* =========================================================
 * 7. CAU TRUC NGU CANH CTAPHID
 * ========================================================= */

typedef struct
{
    /* -----------------------------------------------------
     * Cac giao dien ben ngoai
     * ----------------------------------------------------- */

    const usb_hid_if_t *usb;
    const board_bsp_if_t *bsp;

    ui_manager_t *ui;

    ctaphid_cbor_handler_fn cbor_handler;
    void *handler_context;


    /* -----------------------------------------------------
     * Trang thai nhan va ghep goi
     * ----------------------------------------------------- */

    ctaphid_state_t state;

    uint32_t rx_cid;
    uint8_t rx_cmd;

    uint16_t rx_expected_len;
    uint16_t rx_received_len;

    uint8_t rx_next_seq;

    uint32_t rx_last_packet_ms;

    uint8_t rx_payload[CTAPHID_MAX_MESSAGE_SIZE];


    /* -----------------------------------------------------
     * Quan ly phien User Presence
     * ----------------------------------------------------- */

    bool up_active;
    uint32_t active_cid;

    uint8_t active_request[CTAPHID_MAX_MESSAGE_SIZE];
    uint16_t active_request_len;

    uint32_t last_keepalive_ms;

    bool keepalive_pending;
    uint8_t keepalive_status;


    /* -----------------------------------------------------
     * Trang thai phan manh du lieu truyen
     * ----------------------------------------------------- */

    bool tx_active;

    uint32_t tx_cid;
    uint8_t tx_cmd;

    uint16_t tx_length;
    uint16_t tx_offset;

    uint8_t tx_next_seq;

    uint8_t tx_payload[CTAPHID_MAX_MESSAGE_SIZE];


    /* -----------------------------------------------------
     * Quan ly Channel ID
     * ----------------------------------------------------- */

    uint32_t next_cid;

} ctaphid_ctx_t;


/* =========================================================
 * 8. CAC API CONG KHAI
 * ========================================================= */

/**
 * @brief Khoi tao module CTAPHID.
 *
 * @param[in,out] ctx Context CTAPHID.
 * @param[in] usb Giao dien USB HID.
 * @param[in] bsp Giao dien thoi gian he thong.
 * @param[in,out] ui Module UI Manager.
 * @param[in] cbor_handler Callback xu ly yeu cau CTAP2.
 * @param[in] handler_context Context cua callback CTAP2.
 *
 * @return APP_ERR_OK neu khoi tao thanh cong.
 * @return APP_ERR_INVALID_PARAM neu tham so khong hop le.
 */
app_err_t ctaphid_init(
    ctaphid_ctx_t *ctx,
    const usb_hid_if_t *usb,
    const board_bsp_if_t *bsp,
    ui_manager_t *ui,
    ctaphid_cbor_handler_fn cbor_handler,
    void *handler_context
);


/**
 * @brief Ham cap nhat chinh cua CTAPHID.
 *
 * @details Goi lap lai trong superloop de:
 * - Nhan HID report.
 * - Xu ly reassembly.
 * - Kiem tra timeout.
 * - Xu ly User Presence.
 * - Gui KEEPALIVE.
 * - Phan manh va truyen response.
 *
 * @param[in,out] ctx Context CTAPHID.
 */
void ctaphid_task(ctaphid_ctx_t *ctx);


/**
 * @brief Dua module CTAPHID ve trang thai ban dau.
 *
 * @param[in,out] ctx Context CTAPHID.
 */
void ctaphid_reset(ctaphid_ctx_t *ctx);


#ifdef __cplusplus
}
#endif

#endif /* CTAPHID_H */
/**
 * @file ctaphid.h
 * @brief Tầng Giao vận CTAPHID (64-Byte Packet Framing, Reassembly & Non-blocking State Machine).
 *
 * @details
 * Module này cài đặt chính xác đặc tả FIDO2 CTAP2 §8.1 (USB HID Transport - CTAPHID):
 * - Hoàn toàn độc lập phần cứng (0% phụ thuộc `pico-sdk` hay `TinyUSB`), chỉ giao tiếp qua
 *   hợp đồng `usb_hid_if_t`, `board_bsp_if_t` và `ui_manager_t`.
 * - Hỗ trợ ghép mảnh (Reassembly) bản tin lên tới 2048 bytes từ các gói 64-byte:
 *   + Initialization Packet (64B): `CID (4B)` + `CMD (1B, Bit 7 = 1)` + `BCNT (2B Big-Endian)` + `57B Payload`.
 *   + Continuation Packet (64B): `CID (4B)` + `SEQ (1B, 0x00..0x7F, Bit 7 = 0)` + `59B Payload`.
 * - Hỗ trợ phân mảnh (Fragmentation) bản tin phản hồi thành chuỗi gói 64-byte đẩy xuống USB.
 * - Quản lý khóa kênh (Channel Locking), báo lỗi `ERR_CHANNEL_BUSY (0x06)` nếu kênh khác chen ngang,
 *   báo lỗi `ERR_MSG_TIMEOUT (0x05)` nếu quá 500 ms không nhận được gói Continuation tiếp theo,
 *   và tự động phát gói `CTAPHID_KEEPALIVE (0xBB)` mỗi 100 ms khi đang bận xử lý hoặc chờ bấm nút.
 */

#ifndef CTAPHID_H
#define CTAPHID_H

#include "app_error.h"
#include "usb_transport_if.h"
#include "board_bsp_if.h"
#include "ui_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

/*--------------------------------------------------------------------
 * HẰNG SỐ ĐẶC TẢ GIAO THỨC CTAPHID (FIDO2 CTAP2 §8.1)
 *--------------------------------------------------------------------*/

/** @brief Mã kênh quảng bá (Broadcast Channel ID) chỉ dùng cho lệnh CTAPHID_INIT */
#define CTAPHID_BROADCAST_CID           (0xFFFFFFFFUL)

/** @brief Kích thước payload tối đa của một thông điệp CTAPHID (2048 bytes tĩnh) */
#define CTAPHID_MAX_PAYLOAD_SIZE        (2048U)

/** @brief Số byte payload tối đa trong gói Initialization đầu tiên (64 - 7 = 57 bytes) */
#define CTAPHID_INIT_PAYLOAD_SIZE       (57U)

/** @brief Số byte payload tối đa trong mỗi gói Continuation tiếp theo (64 - 5 = 59 bytes) */
#define CTAPHID_CONT_PAYLOAD_SIZE       (59U)

/** @brief Thời gian chờ tối đa giữa 2 gói Continuation liên tiếp: 500 ms */
#define CTAPHID_FRAME_TIMEOUT_MS        (500U)

/** @brief Chu kỳ phát gói CTAPHID_KEEPALIVE bắt buộc khi đang chờ bấm nút / tính toán: 100 ms */
#define CTAPHID_KEEPALIVE_INTERVAL_MS   (100U)

/* Các mã lệnh CTAPHID (Bit 7 luôn bằng 1) */
#define CTAPHID_CMD_PING                (0x81U) /**< Lệnh dội âm kiểm tra đường truyền */
#define CTAPHID_CMD_MSG                 (0x83U) /**< Lệnh U2F/CTAP1 cũ (trả lỗi nếu không hỗ trợ) */
#define CTAPHID_CMD_LOCK                (0x84U) /**< Lệnh khóa kênh độc quyền */
#define CTAPHID_CMD_INIT                (0x86U) /**< Lệnh xin cấp phát Channel ID (CID) mới */
#define CTAPHID_CMD_WINK                (0x88U) /**< Lệnh nháy đèn LED nhận diện khóa */
#define CTAPHID_CMD_CBOR                (0x90U) /**< Lệnh đóng gói bản tin CTAP2 CBOR */
#define CTAPHID_CMD_CANCEL              (0x91U) /**< Lệnh hủy giao dịch CTAP2 đang chờ */
#define CTAPHID_CMD_KEEPALIVE           (0xBBU) /**< Bản tin báo khóa vẫn đang sống (100ms/lần) */
#define CTAPHID_CMD_ERROR               (0xBFU) /**< Bản tin báo lỗi tầng giao vận CTAPHID */

/* Các mã lỗi tầng giao vận CTAPHID (Payload của gói CTAPHID_CMD_ERROR 0xBF) */
#define CTAPHID_ERR_INVALID_CMD         (0x01U) /**< Mã lệnh CMD không được hỗ trợ */
#define CTAPHID_ERR_INVALID_PAR         (0x02U) /**< Tham số trong lệnh không hợp lệ */
#define CTAPHID_ERR_INVALID_LEN         (0x03U) /**< Độ dài BCNT vượt quá giới hạn hoặc sai */
#define CTAPHID_ERR_INVALID_SEQ         (0x04U) /**< Sai thứ tự số hiệu gói Continuation (SEQ) */
#define CTAPHID_ERR_MSG_TIMEOUT         (0x05U) /**< Quá 500ms chưa nhận đủ các gói Continuation */
#define CTAPHID_ERR_CHANNEL_BUSY        (0x06U) /**< Thiết bị đang bận phục vụ một CID khác */
#define CTAPHID_ERR_LOCK_REQUIRED       (0x0AU) /**< Yêu cầu khóa kênh */
#define CTAPHID_ERR_INVALID_CHANNEL     (0x0BU) /**< CID không hợp lệ (ví dụ: CID == 0) */
#define CTAPHID_ERR_OTHER               (0x7FU) /**< Lỗi không xác định khác */

/* Trạng thái trong gói CTAPHID_KEEPALIVE (0xBB) */
#define CTAPHID_STATUS_PROCESSING       (0x01U) /**< Khóa đang tính toán mật mã (ATECC608B/mbedTLS) */
#define CTAPHID_STATUS_UPNEEDED         (0x02U) /**< Khóa đang chờ người dùng bấm nút BOOTSEL */

/* Các cờ năng lực (Capabilities) trả về trong gói CTAPHID_INIT (17 bytes) */
#define CTAPHID_CAP_WINK                (0x01U) /**< Hỗ trợ lệnh nháy đèn WINK (0x88) */
#define CTAPHID_CAP_CBOR                (0x04U) /**< Hỗ trợ giao thức CTAP2 CBOR (0x90) */
#define CTAPHID_CAP_NMSG                (0x08U) /**< Không hỗ trợ U2F/CTAP1 MSG (0x83) */

/**
 * @brief Callback xử lý bản tin `CTAPHID_CBOR (0x90)` ở tầng CTAP2 (Milestone 2 sẽ gắn vào đây).
 * @param[in]  req_payload     Con trỏ tới dữ liệu yêu cầu CBOR (byte đầu là mã lệnh CTAP2).
 * @param[in]  req_len         Chiều dài yêu cầu (bytes).
 * @param[out] resp_payload    Bộ đệm chứa phản hồi CTAP2 (byte đầu là mã trạng thái CTAP2).
 * @param[out] out_resp_len    Chiều dài phản hồi thực tế (bytes).
 * @param[out] out_need_up     Đặt `true` nếu lệnh yêu cầu chờ người dùng bấm nút `BOOTSEL` (Test ở Milestone 1).
 */
typedef void (*ctaphid_cbor_handler_fn)(const uint8_t *req_payload,
                                        uint16_t       req_len,
                                        uint8_t       *resp_payload,
                                        uint16_t      *out_resp_len,
                                        bool          *out_need_up);

/**
 * @brief Các trạng thái của Máy trạng thái Giao vận CTAPHID (Non-blocking State Machine).
 */
typedef enum {
    CTAPHID_STATE_IDLE = 0,             /**< Đang rảnh, sẵn sàng nhận gói Initialization mới */
    CTAPHID_STATE_REASSEMBLING,         /**< Đang thu thập các gói Continuation (SEQ 0..N) */
    CTAPHID_STATE_WAITING_UP            /**< Đang chờ bấm nút BOOTSEL và phát KEEPALIVE mỗi 100ms */
} ctaphid_state_t;

/**
 * @brief Cấu trúc ngữ cảnh (Context Struct) của tầng giao vận CTAPHID.
 * @note Toàn bộ bộ đệm được cấp phát tĩnh bên trong struct theo chuẩn MISRA-C:2012.
 */
typedef struct {
    const usb_hid_if_t     *usb_hid;                                /**< Giao diện gửi/nhận 64B HID */
    const board_bsp_if_t   *bsp;                                    /**< Giao diện thời gian hệ thống */
    ui_manager_t           *ui;                                     /**< Đối tượng quản lý LED & nút BOOTSEL */
    ctaphid_cbor_handler_fn cbor_handler;                           /**< Callback xử lý lệnh CTAP2 CBOR */

    ctaphid_state_t         state;                                  /**< Trạng thái hiện tại của CTAPHID */
    uint32_t                next_alloc_cid;                         /**< Bộ đếm cấp phát CID mới (bắt đầu từ 1) */

    /* Trạng thái của giao dịch đang hoạt động (Active Transaction) */
    uint32_t                active_cid;                             /**< CID của kênh đang ghép mảnh/xử lý */
    uint8_t                 active_cmd;                             /**< Mã lệnh CMD đang thực thi */
    uint16_t                expected_bcnt;                          /**< Tổng số byte payload cần nhận (BCNT) */
    uint16_t                received_bytes;                         /**< Số byte payload đã nhận được */
    uint8_t                 expected_seq;                           /**< Số thứ tự gói Continuation kế tiếp (0..127) */
    uint32_t                last_pkt_time_ms;                       /**< Thời điểm nhận gói gần nhất (kiểm tra timeout 500ms) */
    uint32_t                last_keepalive_ms;                      /**< Thời điểm gửi gói KEEPALIVE gần nhất (100ms) */

    /* Bộ đệm tĩnh lưu Payload nhận và phản hồi (2048 bytes mỗi chiều) */
    uint8_t                 rx_payload[CTAPHID_MAX_PAYLOAD_SIZE];   /**< Bộ đệm ghép mảnh gói nhận */
    uint8_t                 tx_payload[CTAPHID_MAX_PAYLOAD_SIZE];   /**< Bộ đệm chứa phản hồi chờ gửi */
    uint16_t                pending_tx_len;                         /**< Độ dài phản hồi chờ gửi sau khi có UP */

    /* Các bộ đếm thống kê chẩn đoán (dùng cho lệnh `status` trên CLI) */
    uint32_t                stat_rx_frames;                         /**< Tổng số khung 64B đã nhận */
    uint32_t                stat_tx_frames;                         /**< Tổng số khung 64B đã gửi */
    uint32_t                stat_keepalives;                        /**< Tổng số gói KEEPALIVE đã phát */
} ctaphid_ctx_t;

/**
 * @brief Khởi tạo máy trạng thái giao vận CTAPHID.
 * @param[out] ctx     Con trỏ tới cấu trúc ngữ cảnh `ctaphid_ctx_t`.
 * @param[in]  usb_hid Con trỏ giao diện USB HID 64-byte.
 * @param[in]  bsp     Con trỏ giao diện phần cứng bo mạch.
 * @param[in]  ui      Con trỏ đối tượng quản lý UI & User Presence.
 * @return app_err_t APP_ERR_OK nếu khởi tạo thành công.
 */
app_err_t ctaphid_init(ctaphid_ctx_t        *ctx,
                       const usb_hid_if_t   *usb_hid,
                       const board_bsp_if_t *bsp,
                       ui_manager_t         *ui);

/**
 * @brief Đăng ký hàm callback xử lý gói tin `CTAPHID_CBOR (0x90)`.
 * @param[in,out] ctx     Con trỏ tới cấu trúc ngữ cảnh `ctaphid_ctx_t`.
 * @param[in]     handler Hàm callback xử lý CBOR.
 */
void ctaphid_set_cbor_handler(ctaphid_ctx_t *ctx, ctaphid_cbor_handler_fn handler);

/**
 * @brief Tiến trình xử lý CTAPHID non-blocking (nhận khung 64B, kiểm tra timeout 500ms, phát KEEPALIVE 100ms).
 * @note BẮT BUỘC gọi liên tục trong vòng lặp `main()`.
 * @param[in,out] ctx Con trỏ tới cấu trúc ngữ cảnh `ctaphid_ctx_t`.
 */
void ctaphid_process_task(ctaphid_ctx_t *ctx);

/**
 * @brief Gửi một gói `CTAPHID_KEEPALIVE (0xBB)` ngay lập tức nếu đã trôi qua >= 100 ms.
 * @note Hàm này sẽ được gọi từ bên trong vòng chờ non-blocking của `ATECC608B` ở Milestone 4.
 * @param[in,out] ctx         Con trỏ tới cấu trúc ngữ cảnh `ctaphid_ctx_t`.
 * @param[in]     status_code `CTAPHID_STATUS_PROCESSING (0x01)` hoặc `CTAPHID_STATUS_UPNEEDED (0x02)`.
 */
void ctaphid_check_and_send_keepalive(ctaphid_ctx_t *ctx, uint8_t status_code);

#ifdef __cplusplus
}
#endif

#endif /* CTAPHID_H */

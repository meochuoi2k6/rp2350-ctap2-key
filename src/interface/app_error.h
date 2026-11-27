/**
 * @file app_error.h
 * @brief Mã lỗi thống nhất toàn dự án (Unified Error Codes) theo chuẩn MISRA-C:2012.
 *
 * @details
 * Tại sao phải có file này?
 * - Theo skill `embedded-cstyle` và `embedded-driver-design`, tuyệt đối cấm trả về
 *   các số nguyên thần bí (magic numbers) như `return -1;`, `return -2;`.
 * - Mọi tầng từ Bus Driver, Device Driver, BSP cho tới Module nghiệp vụ đều giao tiếp
 *   qua một kiểu liệt kê (enum) rõ nghĩa `app_err_t`, giúp kiểm tra lỗi chặt chẽ
 *   theo chuẩn MISRA-C:2012 Rule 17.7 (không bao giờ bỏ qua giá trị trả về).
 */

#ifndef APP_ERROR_H
#define APP_ERROR_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Kiểu liệt kê mã trạng thái và lỗi chuẩn của hệ thống.
 */
typedef enum {
    APP_ERR_OK = 0,             /**< Thành công (No error) */
    APP_ERR_INVALID_PARAM,      /**< Tham số truyền vào không hợp lệ (ví dụ: con trỏ NULL) */
    APP_ERR_TIMEOUT,            /**< Quá thời gian chờ (Timeout trên bus I2C/USB hoặc User Presence) */
    APP_ERR_BUSY,               /**< Thiết bị hoặc kênh truyền đang bận xử lý giao dịch khác */
    APP_ERR_NOT_READY,          /**< Ngoại vi chưa khởi tạo hoặc chưa có dữ liệu mới */
    APP_ERR_COMM,               /**< Lỗi truyền thông vật lý (I2C NACK, mất kết nối USB) */
    APP_ERR_CRC,                /**< Lỗi kiểm tra toàn vẹn dữ liệu CRC-16 (ATECC608B) */
    APP_ERR_OVERFLOW,           /**< Tràn bộ đệm tĩnh (Buffer overflow / Payload quá lớn) */
    APP_ERR_NOT_FOUND,          /**< Không tìm thấy dữ liệu hoặc khóa yêu cầu */
    APP_ERR_CANCELED,           /**< Giao dịch bị hủy bởi người dùng hoặc lệnh CTAPHID_CANCEL */
    APP_ERR_CRYPTO              /**< Lỗi thực thi thuật toán mật mã hoặc phần tử bảo mật */
} app_err_t;

#ifdef __cplusplus
}
#endif

#endif /* APP_ERROR_H */

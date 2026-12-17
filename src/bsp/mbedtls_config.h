/**
 * @file mbedtls_config.h
 * @brief Cấu hình tối giản thư viện `mbedTLS` trên `RP2350` cho Baseline CTAP2 (ECDSA P-256 + HW SHA-256).
 *
 * @details
 * Tại sao phải có file này?
 * - Tương tự `tusb_config.h` của `TinyUSB`, thư viện `pico_mbedtls` trong `pico-sdk` yêu cầu một
 *   file `mbedtls_config.h` nằm trong thư mục include của ứng dụng để chọn đúng các thuật toán
 *   cần biên dịch (tránh nhồi toàn bộ TLS/RSA/AES làm phình kích thước Flash không cần thiết).
 * - Kích hoạt `MBEDTLS_SHA256_ALT` để chuyển mọi phép băm SHA-256 của `mbedTLS` xuống bộ tăng
 *   tốc phần cứng SHA-256 trên silicon `RP2350` thông qua `pico_mbedtls.c`.
 */

#ifndef MBEDTLS_CONFIG_H
#define MBEDTLS_CONFIG_H

/* Không dùng entropy hệ điều hành (PC/Linux); dùng TRNG phần cứng của RP2350 qua pico_rand */
#define MBEDTLS_NO_PLATFORM_ENTROPY
#define MBEDTLS_PLATFORM_C

/* Số học đa bội (BigNum) & ASN.1 cho khóa và phép toán đường cong Elliptic */
#define MBEDTLS_BIGNUM_C
#define MBEDTLS_ASN1_PARSE_C
#define MBEDTLS_ASN1_WRITE_C

/* Đường cong Elliptic NIST P-256 (secp256r1) và thuật toán chữ ký số ECDSA */
#define MBEDTLS_ECP_C
#define MBEDTLS_ECP_DP_SECP256R1_ENABLED
#define MBEDTLS_ECP_NO_INTERNAL_RNG
#define MBEDTLS_ECDSA_C

/* Message Digest & SHA-256 dùng phần cứng RP2350 (Hardware Accelerator) */
#define MBEDTLS_MD_C
#define MBEDTLS_SHA256_C
#define MBEDTLS_SHA256_ALT

/* Trao đổi khóa Diffie-Hellman đường cong Elliptic (ECDH) cho ClientPIN (0x06) */
#define MBEDTLS_ECDH_C

/* Mã hóa khối đối xứng AES-256 chế độ CBC cho gói newPinEnc / pinHashEnc / pinToken */
#define MBEDTLS_AES_C
#define MBEDTLS_CIPHER_MODE_CBC

#include "mbedtls/check_config.h"

#endif /* MBEDTLS_CONFIG_H */

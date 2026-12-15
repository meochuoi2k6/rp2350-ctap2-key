/**
 * @file crypto_hal_impl.h
 * @brief Khai báo tầng điều phối Mật mã HAL (Crypto HAL Dispatcher) cho CTAP2/FIDO2 trên RP2350.
 *
 * @details
 * Tại sao phải có module này?
 * - Module `ctap2` (`src/module/ctap2/`) chỉ biết tới bảng hợp đồng trừu tượng `crypto_if_t`
 *   trong `src/interface/crypto_if.h`, hoàn toàn không biết thuật toán mật mã đang chạy
 *   bằng phần mềm/bộ tăng tốc nội của `RP2350` hay chip bảo mật rời `ATECC608B`.
 * - Chiến lược 2 giai đoạn:
 *   + **Phase 1B (Baseline hiện tại):** Dùng phần cứng sẵn có trên `RP2350` (`Hardware TRNG`
 *     qua `pico_rand`, `Hardware SHA-256` qua `pico_sha256`), thư viện `mbedTLS` cho `ECDSA P-256`,
 *     cùng `2 Flash sector` cuối cùng để lưu `master_secret`, `sign_count` và tối đa `14` Resident Key.
 *   + **Phase 2B (Nâng cấp phần cứng):** Kết nối thêm driver `ATECC608B` qua I2C `0x60` để đưa
 *     khóa bí mật và bộ đếm `Counter 0` xuống phần tử bảo mật phần cứng.
 */

#ifndef CRYPTO_HAL_IMPL_H
#define CRYPTO_HAL_IMPL_H

#include "crypto_if.h"
#include "atecc608.h"

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Gắn đối tượng phần tử bảo mật phần cứng `ATECC608B` đã khởi tạo vào Crypto HAL.
 * @details Nếu `se_dev != NULL` và đã khóa (`config_locked && data_locked`), tầng HAL tự động
 *          dùng `ATECC608B` (`Slots 1..14`, `Counter 0`, `TRNG`). Ngược lại (chưa gắn chip hoặc
 *          chip mới chưa Lock OTP), HAL tự động fallback an toàn về `RP2350 Baseline`.
 * @param[in] se_dev Con trỏ tới context `atecc608_t` (hoặc `NULL` để chạy thuần Baseline).
 */
void crypto_hal_attach_se(atecc608_t *se_dev);

/**
 * @brief Lấy con trỏ tới bảng hợp đồng mật mã `crypto_if_t` đã triển khai ở tầng BSP.
 * @return const crypto_if_t* Con trỏ hằng trỏ tới struct tĩnh bất biến trong Flash (`.rodata`).
 */
const crypto_if_t *crypto_hal_get_interface(void);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CRYPTO_HAL_IMPL_H */

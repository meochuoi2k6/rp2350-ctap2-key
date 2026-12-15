/**
 * @file bsp_rp2350.c
 * @brief Cài đặt tầng Board Support Package (BSP) cho Raspberry Pi Pico 2 (RP2350).
 *
 * @details
 * Điểm cốt lõi kỹ thuật nhúng trong file này:
 * 1. Đọc nút `BOOTSEL` an toàn từ SRAM (`__no_inline_not_in_flash_func`):
 *    - Trên Raspberry Pi Pico 2, nút `BOOTSEL` không nối vào chân GPIO thông thường mà nối
 *      trực tiếp vào đường `QSPI_SS_N` (Chip Select của bộ nhớ Flash QSPI ngoại vi) qua điện
 *      trở 1 kOhm xuống GND.
 *    - Bình thường CPU Cortex-M33 thực thi mã lệnh trực tiếp từ chip Flash qua cơ chế XIP
 *      (Execute-In-Place). Nếu ta thả nổi chân `QSPI_SS_N` trong khi CPU đang đọc lệnh từ
 *      Flash, bus QSPI sẽ bị gián đoạn và gây treo hệ thống (HardFault) ngay lập tức!
 *    - Do đó, hàm đọc `BOOTSEL` BẮT BUỘC phải:
 *      (a) Được đặt trong bộ nhớ SRAM (`__no_inline_not_in_flash_func`).
 *      (b) Tạm thời vô hiệu hóa toàn bộ ngắt (`save_and_disable_interrupts`) để tránh bất kỳ
 *          ISR nào nằm trong Flash kích hoạt giữa chừng.
 *      (c) Vô hiệu hóa Output Enable của chân `QSPI_SS` bằng `ioqspi_hw->io[1].ctrl`
 *          (`OEOVER = DISABLE`, theo RP2350 Datasheet `RP-008373-DS-4` §9.11.2 Table 858 tr. 686–687).
 *          Mạch pad `PADS_QSPI: GPIO_QSPI_SS` mặc định đã bật sẵn Input Enable (`IE=1`),
 *          tắt Output Disable (`OD=0`) và bật Pull-up (`PUE=1`, Table 942 tr. 733) nên không cần
 *          can thiệp `pads_qspi_hw` (chú ý: trong `PADS_QSPI`, `GPIO_QSPI_SS` nằm ở chỉ số `io[5]`
 *          offset `0x018` chứ không phải `io[1]`!).
 *      (d) Chờ tụ ký sinh ổn định điện áp (~1–2 us) bằng vòng lặp `nop`, đọc mức logic của
 *          `QSPI_CSN` tại **bit 27** (`SIO_GPIO_HI_IN_QSPI_CSN_BITS`) trong `sio_hw->gpio_hi_in`
 *          (RP2350 Datasheet §3.1.11 Table 20 tr. 57), rồi khôi phục `OEOVER = NORMAL` trước
 *          khi bật lại ngắt.
 * 2. Xử lý lỗi phần cứng Silicon `Erratum RP2350-E9` cho nút nhấn phụ (`GPIO 14`):
 *    - Theo RP2350 Datasheet Appendix D.5.1 (tr. 1358–1359 / PDF tr. 1359–1360), trên silicon
 *      RP2350 A2 (đã sửa trên A3), các chân Bank 0 GPIO 0..47 khi cấu hình Input bị rò dòng
 *      ~120 uA giữ chân ở ~2.2 V nếu thả nổi hoặc dùng `gpio_pull_down`.
 *    - Giải pháp chuẩn: Cấu hình nút nhấn kiểu Active-Low (nhấn nối GND) kết hợp điện trở
 *      kéo lên nội (`gpio_pull_up`), hoặc kéo xuống ngoài <= 8.2 kOhm.
 */

#include "bsp_rp2350.h"

#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "hardware/structs/ioqspi.h"
#include "hardware/structs/sio.h"

/* Trạng thái hiện tại của đèn LED để phục vụ hàm toggle (MISRA-C Rule 8.7: static nội bộ) */
static bool s_led_state = false;

/**
 * @brief Đọc trạng thái nút BOOTSEL từ SRAM trên vi điều khiển RP2350 / RP2040.
 *
 * @return bool `true` nếu nút BOOTSEL đang được nhấn (mức LOW trên QSPI_CSn), `false` nếu nhả.
 * @note Hàm này được đánh dấu `__no_inline_not_in_flash_func` để trình biên dịch và linker
 *       đặt toàn bộ thân hàm vào vùng bộ nhớ SRAM (`.time_critical`), đảm bảo CPU không
 *       truy cập QSPI Flash (RP2350 Datasheet §4.4 Fig. 16 tr. 315) trong suốt quá trình
 *       thả nổi chân Chip Select (`CSn`).
 */
bool __no_inline_not_in_flash_func(bsp_rp2350_read_bootsel_ram)(void)
{
    /*
     * Trong `ioqspi_hw_t` (`IO_QSPI_BASE = 0x40030000`, RP2350 Datasheet §9.11.2 Table 850 tr. 682):
     * trên RP2350 hai thanh ghi USBPHY nằm ở offset 0x000..0x00c trước mảng `io[6]`, nên
     * `ioqspi_hw->io[0]` là `GPIO_QSPI_SCLK` (0x010) và `ioqspi_hw->io[1]` là `GPIO_QSPI_SS` (0x018).
     */
    const uint32_t CS_PIN_INDEX = 1U;

    /*
     * Bước 1: Tắt toàn bộ ngắt trên Core hiện tại.
     * Tại sao? Vì bảng vector ngắt hoặc các hàm xử lý ngắt (như USB IRQ) có thể chứa
     * các lệnh nằm trong Flash. Nếu ngắt nổ ra khi chân QSPI_SS đang bị thả nổi, CPU sẽ
     * đọc rác từ Flash và gây lỗi HardFault.
     */
    /* MISRA-C:2012 Deviation: Rule 11.4 - Truy cập thanh ghi phần cứng qua SDK macro */
    uint32_t irq_flags = save_and_disable_interrupts();

    /*
     * Bước 2: Tạm thời vô hiệu hóa bộ điều khiển Output của chân QSPI_SS (thả nổi High-Z).
     * Đặt trường OEOVER (bits 15:14, Table 858 tr. 686–687) thành giá trị 2 (DISABLE).
     */
    hw_write_masked(&ioqspi_hw->io[CS_PIN_INDEX].ctrl,
                    (uint32_t)IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_VALUE_DISABLE << IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_LSB,
                    IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_BITS);

    /*
     * Bước 3: Chờ khoảng 1 - 2 micro-giây bằng vòng lặp `nop` trong thanh ghi CPU.
     * Tại sao không gọi `sleep_us(1)`? Vì `sleep_us()` có thể nằm trong Flash!
     * Tại sao phải chờ? Chân QSPI_SS có điện trở kéo lên (Pull-up) và điện dung ký sinh
     * của đường mạch. Khi vừa thả nổi, cần ~1-2 us để điện áp trên chân ổn định ở mức 3.3V
     * (khi nhả nút) hoặc xả xuống ~0V qua điện trở 1 kOhm (khi nhấn nút BOOTSEL).
     */
    for (volatile uint32_t i = 0U; i < 1000U; ++i) {
        __asm volatile ("nop");
    }

    /*
     * Bước 4: Đọc trạng thái mức logic của chân QSPI_SS từ thanh ghi `sio_hw->gpio_hi_in`.
     * Lưu ý khác biệt phần cứng giữa RP2040 và RP2350:
     * - RP2040: `QSPI_SS` nằm ở bit 1 (`1UL << 1U`).
     * - RP2350: Theo Table 20 tr. 57 (`SIO: GPIO_HI_IN`, offset `0x008`), bits 15:0 là
     *   `GPIO32..47`, còn `QSPI_CSN` nằm ở **bit 27** (`SIO_GPIO_HI_IN_QSPI_CSN_BITS`).
     * Nút BOOTSEL là Active-Low: khi nhấn nút, chân CS bị kéo xuống mức 0 (LOW).
     */
#if defined(PICO_RP2040) && (PICO_RP2040 != 0)
    uint32_t cs_bit_mask = (1UL << CS_PIN_INDEX);
#else
    uint32_t cs_bit_mask = SIO_GPIO_HI_IN_QSPI_CSN_BITS;
#endif
    bool is_pressed = ((sio_hw->gpio_hi_in & cs_bit_mask) == 0UL);

    /*
     * Bước 5: Khôi phục chân QSPI_SS về chế độ điều khiển phần cứng bình thường (OEOVER = 0: NORMAL)
     * để bộ điều khiển QMI/XIP tiếp tục đọc code từ Flash.
     */
    hw_write_masked(&ioqspi_hw->io[CS_PIN_INDEX].ctrl,
                    (uint32_t)IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_VALUE_NORMAL << IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_LSB,
                    IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_BITS);

    /* Bước 6: Khôi phục trạng thái ngắt ban đầu */
    restore_interrupts(irq_flags);

    return is_pressed;
}

/**
 * @brief Khởi tạo GPIO cho đèn Status LED (GPIO 25) và nút nhấn phụ (GPIO 14).
 *
 * @return app_err_t `APP_ERR_OK` sau khi hoàn tất cấu hình GPIO.
 */
static app_err_t bsp_rp2350_init(void)
{
    /* Khởi tạo đèn LED trạng thái trên GPIO 25 (Output, mặc định tắt) */
    gpio_init(BSP_PIN_STATUS_LED);
    gpio_set_dir(BSP_PIN_STATUS_LED, (bool)GPIO_OUT);
    gpio_put(BSP_PIN_STATUS_LED, false);
    s_led_state = false;

    /*
     * Khởi tạo nút nhấn phụ trên GPIO 14 (Input, Active-Low).
     * BẮT BUỘC dùng `gpio_pull_up` để tuân thủ workaround cho lỗi silicon RP2350-E9.
     */
    gpio_init(BSP_PIN_EXT_BUTTON);
    gpio_set_dir(BSP_PIN_EXT_BUTTON, (bool)GPIO_IN);
    gpio_pull_up(BSP_PIN_EXT_BUTTON);

    return APP_ERR_OK;
}

/**
 * @brief Lấy thời gian hệ thống hiện tại tính bằng mili-giây (ms).
 *
 * @return uint32_t Số mili-giây trôi qua kể từ lúc khởi động chip.
 */
static uint32_t bsp_rp2350_get_time_ms(void)
{
    return to_ms_since_boot(get_absolute_time());
}

/**
 * @brief Lấy thời gian hệ thống hiện tại tính bằng micro-giây (us).
 *
 * @return uint64_t Số micro-giây trôi qua kể từ lúc khởi động chip.
 */
static uint64_t bsp_rp2350_get_time_us(void)
{
    return to_us_since_boot(get_absolute_time());
}

/**
 * @brief Bật hoặc tắt đèn Status LED trên GPIO 25.
 *
 * @param[in] on `true` để bật sáng LED, `false` để tắt LED.
 */
static void bsp_rp2350_led_set(bool on)
{
    s_led_state = on;
    gpio_put(BSP_PIN_STATUS_LED, on);
}

/**
 * @brief Đảo trạng thái hiện tại của đèn Status LED trên GPIO 25.
 */
static void bsp_rp2350_led_toggle(void)
{
    s_led_state = !s_led_state;
    gpio_put(BSP_PIN_STATUS_LED, s_led_state);
}

/**
 * @brief Đọc trạng thái nút nhấn User Presence (kết hợp nút BOOTSEL hoặc nút phụ GPIO 14).
 *
 * @return bool `true` nếu người dùng đang nhấn một trong hai nút, `false` nếu không nhấn.
 */
static bool bsp_rp2350_button_read_raw(void)
{
    /* Kiểm tra nút nhấn ngoài trên GPIO 14 trước (Active-Low -> mức 0 là đang nhấn) */
    bool ext_pressed = !gpio_get(BSP_PIN_EXT_BUTTON);
    bool bootsel_pressed = bsp_rp2350_read_bootsel_ram();

    return (ext_pressed || bootsel_pressed);
}

/* Bảng hàm giao diện BSP tĩnh, chỉ đọc (`const` theo MISRA-C Rule 8.13 / 8.7) */
static const board_bsp_if_t s_bsp_rp2350_if = {
    .init            = bsp_rp2350_init,
    .get_time_ms     = bsp_rp2350_get_time_ms,
    .get_time_us     = bsp_rp2350_get_time_us,
    .led_set         = bsp_rp2350_led_set,
    .led_toggle      = bsp_rp2350_led_toggle,
    .button_read_raw = bsp_rp2350_button_read_raw
};

/**
 * @brief Lấy con trỏ tới bảng giao diện trừu tượng BSP cho bo mạch RP2350 Pico 2.
 *
 * @return const board_bsp_if_t* Con trỏ tới struct hằng `s_bsp_rp2350_if`.
 */
const board_bsp_if_t *bsp_rp2350_get_interface(void)
{
    return &s_bsp_rp2350_if;
}

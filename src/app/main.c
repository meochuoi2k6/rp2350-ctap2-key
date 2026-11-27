#include <stdint.h>
#include <stdbool.h>
#include "board_bsp_if.h"
#include "bsp_rp2350.h"

#define LED_BLINK_PERIOD_MS (500U)


int main(void) {
    const board_bsp_if_t *bsp = bsp_rp2350_get_interface();
    (void)bsp->init(); /* Ép (void) theo MISRA-C Rule 17.7 nếu chưa xử lý mã lỗi trả về */

    uint32_t last_toggle_ms = bsp->get_time_ms();

    while(true) {
        uint32_t now_ms = bsp->get_time_ms();
        if (bsp->button_read_raw()) {
            /* Đang nhấn BOOTSEL: giữ đèn sáng liên tục */
            bsp->led_set(true);
            last_toggle_ms = now_ms;
        } else {
            /* Nhả nút: nháy đèn mỗi 500 ms */
            if ((now_ms - last_toggle_ms) >= LED_BLINK_PERIOD_MS) {
                bsp->led_toggle();
                last_toggle_ms = now_ms;
            }
        }
    }
    return 0;
}
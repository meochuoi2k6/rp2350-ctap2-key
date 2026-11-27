#include "usb_composite.h"

typedef struct {
    uint8_t frames[HID_QUEUE_CAPACITY][USB_HID_REPORT_SIZE];
    uint8_t head;
    uint8_t tail;
    uint8_t count;
} hid_ring_queue_t;

static hid_ring_queue_t s_hid_rx_queue;
static hid_ring_queue_t s_hid_tx_queue;

static bool s_usb_mounted = false;

static bool hid_queue_push(hid_ring_queue_t* q, uint8_t* in_frame){
    if(q == NULL || in_frame == NULL) {
        return false;
    } else {
        //Do nothing.
    }

    if(q->count >= HID_QUEUE_CAPACITY) {
        return false;
    } else {
        //Do nothing.
    }

    memcpy(q->frames[q->head], in_frame, USB_HID_REPORT_SIZE);
    q->head = (uint8_t)((q->head + 1U) % HID_QUEUE_CAPACITY);
    q->count = (uint8_t)(q->count + 1U);
}

static bool hid_queue_pop(hid_ring_queue_t* q, uint8_t* out_frame) {
    if(q == NULL || out_frame == NULL) {
        return false;
    } else {
        //Do nothing.
    }

    if(q->count == 0) {
        return false;
    } else {
        //Do nothing.
    }

    memcpy(q->frames[q->tail], out_frame, USB_HID_REPORT_SIZE);
    q->tail = (uint8_t)((q->tail + 1U) % HID_QUEUE_CAPACITY);
    q->count = (uint8_t)(q->count - 1U);
}




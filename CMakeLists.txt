cmake_minimum_required(VERSION 3.13)

# ==============================================================================
# KHỐI 1: Chọn bo mạch & tự tải pico-sdk (PHẢI đặt TRƯỚC include pico_sdk_import)
# ==============================================================================
set(PICO_BOARD pico2 CACHE STRING "Target board")
set(PICO_PLATFORM rp2350-arm-s CACHE STRING "Target MCU platform")

if(NOT DEFINED ENV{PICO_SDK_PATH} AND NOT PICO_SDK_PATH)
    set(PICO_SDK_FETCH_FROM_GIT ON CACHE BOOL "Auto-fetch Pico SDK" FORCE)
    set(PICO_SDK_FETCH_FROM_GIT_TAG "2.1.0" CACHE STRING "Pico SDK version" FORCE)
endif()

# ==============================================================================
# KHỐI 2: Nạp SDK & khai báo dự án C11
# ==============================================================================
include(pico_sdk_import.cmake)

project(rp2350_ctap2_key C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

# ==============================================================================
# KHỐI 3: Khai báo file mã nguồn của bạn & thư viện SDK cần dùng
# ==============================================================================
set(APP_SOURCES
    src/app/main.c
    src/bsp/bsp_rp2350.c
    src/bsp/usb_descriptors.c
    src/bsp/usb_composite.c
    src/bsp/crypto_hal_impl.c
    src/driver/bus/i2c_bus_rp2350.c
    src/driver/device/ssd1306.c
    src/driver/device/atecc608.c
    src/module/ui_manager/ui_manager.c
    src/module/ctaphid/ctaphid.c
    src/module/ctap2/cbor_codec.c
    src/module/ctap2/ctap2.c
)

add_executable(${PROJECT_NAME} ${APP_SOURCES})

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src/interface
    ${CMAKE_CURRENT_LIST_DIR}/src/bsp
    ${CMAKE_CURRENT_LIST_DIR}/src/driver/bus
    ${CMAKE_CURRENT_LIST_DIR}/src/driver/device
    ${CMAKE_CURRENT_LIST_DIR}/src/module/ui_manager
    ${CMAKE_CURRENT_LIST_DIR}/src/module/ctaphid
    ${CMAKE_CURRENT_LIST_DIR}/src/module/ctap2
)

# Tăng kích thước Stack lên 16 KB (mặc định SDK là 2 KB) để đủ chỗ cho CTAP2 + mbedTLS ECDSA P-256
target_compile_definitions(${PROJECT_NAME} PRIVATE
    PICO_STACK_SIZE=0x4000
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    pico_stdlib
    pico_unique_id
    pico_sha256
    pico_rand
    pico_flash
    pico_mbedtls
    hardware_gpio
    hardware_sync
    hardware_i2c
    tinyusb_device
    tinyusb_board

)

# ==============================================================================
# KHỐI 4: Bật cờ kiểm tra MISRA-C:2012 CHỈ RIÊNG cho file của bạn (tránh lỗi SDK)
# ==============================================================================
set(MISRA_C_FLAGS
    -Wall
    -Wextra
    -Werror
    -Wconversion
    -Wsign-conversion
    -Wshadow
    -Wstrict-prototypes
    -Wmissing-prototypes
    -Wundef
    -Wvla
    -Wformat=2
    -Wcast-align
    -Wpointer-arith
)

set_source_files_properties(${APP_SOURCES} PROPERTIES
    COMPILE_OPTIONS "${MISRA_C_FLAGS}"
)

# ==============================================================================
# KHỐI 5: Tắt stdio USB mặc định của SDK & Xuất file nạp .uf2 cho Pico 2
# ==============================================================================
# Phải tắt stdio_usb (0) vì ta tự viết USB Descriptor Composite ở usb_descriptors.c;
# nếu bật 1, SDK sẽ tự chèn bộ descriptor riêng gây lỗi trùng ký hiệu (redefinition).
pico_enable_stdio_usb(${PROJECT_NAME} 0)
pico_enable_stdio_uart(${PROJECT_NAME} 0)

pico_add_extra_outputs(${PROJECT_NAME})
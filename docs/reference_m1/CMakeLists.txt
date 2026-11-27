cmake_minimum_required(VERSION 3.13)

# ============================================================================
# 1. CẤU HÌNH BO MẠCH MỤC TIÊU: RASPBERRY PI PICO 2 (VI ĐIỀU KHIỂN RP2350)
# ============================================================================
set(PICO_BOARD pico2 CACHE STRING "Target board: Raspberry Pi Pico 2 (RP2350)")
set(PICO_PLATFORM rp2350-arm-s CACHE STRING "Target platform: RP2350 ARM Cortex-M33 Secure")

# Tự động tải Pico SDK 2.1.0 nếu máy chưa thiết lập biến môi trường PICO_SDK_PATH
if(NOT DEFINED ENV{PICO_SDK_PATH} AND NOT PICO_SDK_PATH)
    set(PICO_SDK_FETCH_FROM_GIT ON CACHE BOOL "Auto-fetch Pico SDK if not installed" FORCE)
    set(PICO_SDK_FETCH_FROM_GIT_TAG "2.1.0" CACHE STRING "Pico SDK release tag" FORCE)
endif()

include(pico_sdk_import.cmake)

project(rp2350_ctap2_key C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

# Khởi tạo Raspberry Pi Pico SDK
pico_sdk_init()

# ============================================================================
# 2. CÁC CỜ CHUYỂN ĐỔI KIẾN TRÚC 2 GIAI ĐOẠN (DUAL-MODE SAFETY STRATEGY FLAGS)
# ============================================================================
option(USE_HARDWARE_SE        "Enable ATECC608B Hardware Secure Element with auto fallback" ON)
option(USE_CUSTOM_ATECC_DRIVER "Use custom datasheet-level MISRA-C ATECC608B I2C driver"   ON)
option(USE_CUSTOM_OLED_DRIVER  "Use custom datasheet-level MISRA-C SSD1306 I2C driver"     ON)

# ============================================================================
# 3. ĐỊNH NGHĨA TARGET FIRMWARE & CẤU TRÚC 5 TẦNG (5-LAYER ARCHITECTURE)
# ============================================================================
set(PROJECT_SOURCES
    src/app/main.c
    src/bsp/bsp_rp2350.c
    src/bsp/usb_descriptors.c
    src/bsp/usb_composite.c
    src/module/ui_manager/ui_manager.c
    src/module/ctaphid/ctaphid.c
)

add_executable(${PROJECT_NAME} ${PROJECT_SOURCES})

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src/interface
    ${CMAKE_CURRENT_LIST_DIR}/src/bsp
    ${CMAKE_CURRENT_LIST_DIR}/src/module/ui_manager
    ${CMAKE_CURRENT_LIST_DIR}/src/module/ctaphid
)

# Truyền các cờ cấu hình xuống mã nguồn C dưới dạng preprocessor macros
if(USE_HARDWARE_SE)
    target_compile_definitions(${PROJECT_NAME} PRIVATE APP_USE_HARDWARE_SE=1)
endif()
if(USE_CUSTOM_ATECC_DRIVER)
    target_compile_definitions(${PROJECT_NAME} PRIVATE APP_USE_CUSTOM_ATECC_DRIVER=1)
endif()
if(USE_CUSTOM_OLED_DRIVER)
    target_compile_definitions(${PROJECT_NAME} PRIVATE APP_USE_CUSTOM_OLED_DRIVER=1)
endif()

# ============================================================================
# 4. BỘ CỜ KIỂM TRA CHUẨN CÔNG NGHIỆP MISRA-C:2012 NGHIÊM NGẶT
# ============================================================================
# Áp dụng riêng trên các file nguồn trong `src/` để không bị nhiễu bởi mã nguồn
# bên trong `pico-sdk` hoặc `TinyUSB` (Rule Isolation / Deviation).
set(MISRA_C_STRICT_FLAGS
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

set_source_files_properties(${PROJECT_SOURCES} PROPERTIES
    COMPILE_OPTIONS "${MISRA_C_STRICT_FLAGS}"
)

# ============================================================================
# 5. LIÊN KẾT THƯ VIỆN & XUẤT FILE NHỊ PHÂN `.UF2` CHO PICO 2
# ============================================================================
target_link_libraries(${PROJECT_NAME} PRIVATE
    pico_stdlib
    pico_unique_id
    hardware_gpio
    hardware_sync
    tinyusb_device
    tinyusb_board
)

# Tắt stdio mặc định của pico-sdk vì chúng ta quản lý trực tiếp USB Composite (HID + CDC)
pico_enable_stdio_usb(${PROJECT_NAME} 0)
pico_enable_stdio_uart(${PROJECT_NAME} 0)

# Tạo đầy đủ các định dạng nạp firmware (.uf2, .bin, .hex, .map, .dis)
pico_add_extra_outputs(${PROJECT_NAME})

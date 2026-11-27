---
name: misra-c-compliance
description: >-
  MISRA-C:2012 coding standard enforcement and static analysis checklist for safety- and
  security-critical embedded C firmware. Activate this skill whenever writing, modifying,
  or reviewing any C source (.c) or header (.h) file in this project.
---

# MISRA-C:2012 Embedded Firmware Compliance Specification

All project source code under `src/` MUST strictly follow **MISRA-C:2012** rules. Any deviation required by vendor SDK headers (`pico-sdk`, `TinyUSB`, `mbedTLS`) must be isolated in HAL boundary files and documented with a `/* MISRA-C Deviation: [Rule X.Y] - Reason */` comment.

---

## 1. Mandatory MISRA-C:2012 Rules for This Project

### A. Memory & Stack Determinism (Dir 4.12, Rule 17.2, Rule 18.8, Rule 21.3)
- **NO Dynamic Memory Allocation:** Never use `malloc()`, `calloc()`, `realloc()`, or `free()`. All buffers (`CTAPHID` reassembly buffer, `CBOR` buffers, `ATECC608B` packet buffers) MUST be statically allocated with compile-time constant sizes.
- **NO Variable-Length Arrays (VLAs):** Array dimensions must be compile-time constants (`#define` or `enum`).
- **NO Recursion:** Functions must never call themselves directly or indirectly (even in the CBOR parser — use bounded iteration or explicit depth-limited state structs).

### B. Data Types, Literals & Type Conversions (Dir 4.6, Rule 7.2, Rule 10.1–10.8)
- **Fixed-Width Types Only (`Dir 4.6`):** Never use basic `int`, `short`, `long`, `unsigned`, or `unsigned char` for numeric values. Always use `<stdint.h>` (`uint8_t`, `uint16_t`, `uint32_t`, `int32_t`), `<stddef.h>` (`size_t`), and `<stdbool.h>` (`bool`). Use `char` strictly for ASCII text strings.
- **Unsigned Suffix `'U'` (`Rule 7.2`):** Append `U` to all unsigned integer literals and hex masks (e.g., `0x8005U`, `64U`, `0xFFU`, `0U`).
- **Bitwise Operations Only on Unsigned Types (`Rule 10.1`):** Never perform shift (`<<`, `>>`) or bitwise (`&`, `|`, `^`, `~`) operations on signed integers or `bool`.
- **No Implicit Narrowing or Sign Conversions (`Rule 10.3`):** Explicitly cast expressions after arithmetic or shifts on small integer types (e.g., `crc_out[0] = (uint8_t)(crc & 0xFFU);`).
- **Boolean Conditions (`Rule 14.4`):** Controlling expressions of `if` and `while` must have essential Boolean type. Write `if (len != 0U)` or `if (ptr != NULL)` instead of `if (len)` or `if (ptr)`.

### C. Pointer Safety & Endianness (Rule 8.13, Rule 11.3, Rule 18.1)
- **`const` Qualification (`Rule 8.13`):** Every pointer parameter that does not modify the pointed-to object MUST be declared `const` (e.g., `const uint8_t *buf`).
- **No Unaligned Pointer Casts (`Rule 11.3`):** Never cast a `uint8_t *` byte buffer to `uint16_t *` or `uint32_t *` (violates strict aliasing and causes hard-faults on unaligned memory). Always assemble multi-byte integers explicitly via shift and mask:
  ```c
  uint16_t bcnt = (uint16_t)(((uint16_t)pkt[5] << 8U) | (uint16_t)pkt[6]);
  ```
- **Bounds Checking (`Dir 4.1`, `Rule 18.1`):** Validate all buffer indices and payload lengths (`bcnt <= CTAPHID_MAX_PAYLOAD_SIZE`) before writing or copying data.

### D. Control Flow & Function Design (Rule 8.2, Rule 8.7, Rule 15.5, Rule 15.6, Rule 16.4, Rule 17.7)
- **Mandatory Braces (`Rule 15.6`):** The body of every `if`, `else if`, `else`, `while`, `for`, and `do` statement MUST be enclosed in braces `{ ... }`, even for a single statement.
- **Switch Statements (`Rule 16.4`):** Every `switch` statement MUST contain a `default:` clause, and every non-empty `case` clause must terminate with an explicit `break;` or `return`.
- **Function Prototypes (`Rule 8.2`):** Functions taking no arguments MUST explicitly specify `(void)` in both declaration and definition (`void ctaphid_init(void);`).
- **Internal Linkage (`Rule 8.7`):** All functions and file-scope variables not shared across translation units MUST be declared `static`.
- **Check All Return Values (`Rule 17.7`):** Never ignore the return value of a function returning an error status. If a return value is intentionally unused (e.g., a debug print), cast it explicitly to `(void)`.
- **No `goto` (`Rule 15.1`):** Do not use `goto`. Use structured control flow and helper functions.

---

## 2. Compiler Warning Flags, Vendor SDK Isolation & Static Analysis Verification
To prevent third-party headers (`pico-sdk`, `TinyUSB`, `mbedTLS`) from triggering false-positive `-Wconversion` / `-Wsign-conversion` warnings while keeping 100% strict MISRA-C checking on our code under `src/`:
1. **Include vendor headers as `SYSTEM` includes** (or isolate vendor calls strictly inside `src/bsp/` and `src/driver/bus/`).
2. **Apply strict MISRA-C flags specifically to project source files** in `CMakeLists.txt`:
```cmake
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
```
3. **Documented Deviations:** Every unavoidable vendor macro/register access in `src/bsp/` (e.g., `io_qspi_hw` register pointer cast in `BOOTSEL` RAM function) MUST carry an inline comment:
   `/* MISRA-C:2012 Deviation: Rule 11.4 (Advisory) - Hardware peripheral register address cast required by RP2350 QSPI controller */`
4. When `cppcheck` is available on the host system, verify compliance using:
```bash
cppcheck --enable=warning,style,performance,portability --std=c11 src/
```

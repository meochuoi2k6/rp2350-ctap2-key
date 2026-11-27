---
name: atecc608-datasheet-spec
description: >-
  Datasheet-accurate I2C protocol specification for Microchip ATECC608A/ATECC608B
  Secure Element: Wake pulse timing, Word Address bytes, Command packet structure,
  reflected CRC-16 (0x8005) algorithm, execution timing, and Opcodes. Activate this
  skill whenever writing or testing the ATECC608B I2C driver or hardware crypto HAL.
---

# Microchip ATECC608A / ATECC608B Low-Level I2C Specification

## 1. I2C Address & Wake / Idle / Sleep Sequence
- **7-bit I2C Address:** `0x60`
- **Wake Condition:**
  1. Generate a low pulse on `SDA` for at least `60 µs` (e.g., write byte `0x00` to I2C address `0x00` at 100 kHz, or toggle `SDA` GPIO low for `80 µs` then restore I2C peripheral).
  2. Wait `t_WHI = 1500 µs` (`sleep_us(1500)`).
  3. Read 4-byte status block from `0x60`: Expected wake response is `0x04, 0x11, 0x33, 0x43`.
- **Word Address Values (First byte after I2C SLA+W):**
  - `0x00`: Reset I/O buffer
  - `0x01`: Sleep mode
  - `0x02`: Idle mode (retains TempKey / RNG seed in SRAM)
  - `0x03`: Command execution

## 2. Command & Response Packet Format
- **Send to I2C (`0x60`):**
  `[WordAddr = 0x03] [Count (1B)] [Opcode (1B)] [Param1 (1B)] [Param2 (2B LE)] [Data (0..N B)] [CRC-16 (2B LE)]`
  - `Count` = `1 (Count) + 1 (Opcode) + 1 (Param1) + 2 (Param2) + N (Data) + 2 (CRC)` = `7 + N`.
  - **CRITICAL:** `WordAddr (0x03)` is NOT included in `Count` and NOT included in `CRC-16` calculation!
- **Read from I2C (`0x60`):**
  `[Count (1B)] [Data / Status (Count - 3 bytes)] [CRC-16 (2B LE)]`

## 3. Exact Microchip CRC-16 Algorithm (Polynomial `0x8005`, Bit-Reflected Input)
Calculate over all bytes from `Count` up to the last `Data` byte:
```c
void atca_calc_crc16(const uint8_t *data, size_t len, uint8_t crc_out[2]) {
    uint16_t crc = 0x0000;
    for (size_t i = 0; i < len; i++) {
        for (uint8_t shift = 0x01; shift > 0x00; shift <<= 1) {
            uint8_t data_bit = (data[i] & shift) ? 1 : 0;
            uint8_t crc_bit = crc >> 15;
            crc <<= 1;
            if (data_bit != crc_bit) {
                crc ^= 0x8005;
            }
        }
    }
    crc_out[0] = (uint8_t)(crc & 0xFF);        // LSB first
    crc_out[1] = (uint8_t)((crc >> 8) & 0xFF); // MSB second
}
```

## 4. Key Opcodes & Typical Execution Wait Times (Non-Blocking Polling Required)
- `ATCA_INFO (0x30)`: Read 4-byte revision (`Param1=0x00, Param2=0x0000`), wait `2 ms`.
- `ATCA_RANDOM (0x1B)`: Generate 32-byte TRNG (`Param1=0x00, Param2=0x0000`), wait `23 ms`.
- `ATCA_NONCE (0x16)`: Load 32-byte message digest into `TempKey` (`Param1=0x03` pass-through, `Param2=0x0000`, `Data=32B`), wait `7 ms`.
- `ATCA_GENKEY (0x40)`:
  - Generate new ECC P-256 Private Key in `Slot`: `Param1=0x04`, `Param2=SlotID`, typical `65 ms`, max `115 ms` (returns 64B Public Key `X || Y`).
  - Compute Public Key from existing Private Key in `Slot`: `Param1=0x00`, `Param2=SlotID`, typical `65 ms`, max `115 ms`.
- `ATCA_SIGN (0x41)`: ECDSA sign 32-byte digest in `TempKey` (`Param1=0x80` External, `Param2=SlotID`), typical `50 ms`, max `60 ms` (returns 64B raw signature `R || S` which must then be converted to ASN.1 DER!).
- `ATCA_PRIVWRITE (0x46)`: Write 32-byte ECC P-256 Private Key into `Slot` (Wait `50 ms`) — or use Hybrid Hardware-Rooted Key Wrapping (Option A/B) where Slot 0 holds the Hardware Master Key / HMAC Key.
- `ATCA_HMAC (0x11)` / `ATCA_SHA (0x47, Mode=0x04 HMAC_INIT)`: Compute Hardware HMAC-SHA256 using secret key in `Slot` without ever exposing the key on the I2C bus (Wait `25 ms`).
- `ATCA_COUNTER (0x24)`:
  - Read Monotonic Counter (`Param1=0x00`, `Param2=0x0000` for Counter 0), wait `20 ms` (returns 4-byte LE counter).
  - Increment Monotonic Counter (`Param1=0x01`, `Param2=0x0000` for Counter 0), wait `20 ms` (returns 4-byte LE incremented counter).

## 5. Non-Blocking Command Execution State Machine & I2C Bus Recovery
- **NEVER block with `sleep_ms(115)` during `ATCA_GENKEY` or `ATCA_SIGN`:** Blocking > 100 ms violates CTAP2 `CTAPHID_KEEPALIVE (0xBB)` timing and stalls `tud_task()`.
- **Non-Blocking Poll Architecture:**
  1. `ATCA_STATE_WAKE`: Trigger 60–80 µs SDA low pulse, record timestamp `t_start`.
  2. `ATCA_STATE_WAIT_WHI`: Yield to superloop (`tud_task()`) until `(now - t_start) >= 1500 µs`, then read 4-byte Wake status (`0x04, 0x11, 0x33, 0x43`).
  3. `ATCA_STATE_SEND_CMD`: Send `[0x03][Count][Opcode][Param1][Param2][Data][CRC16]`, record `t_cmd`.
  4. `ATCA_STATE_WAIT_EXEC`: Yield to superloop (`tud_task()` + `KEEPALIVE` every 100 ms). After `t_typical` elapses, poll `i2c_read_timeout_us(0x60)` every `2 ms` (chip NACKs while busy, ACKs when response is ready) up to `t_max`.
  5. `ATCA_STATE_READ_RESP`: Verify response `CRC-16` and send `WordAddr = 0x02 (Idle)` or `0x01 (Sleep)`.
- **I2C Bus Recovery (9-Clock Pulse):** If `SDA` is stuck LOW at startup or after a timeout, switch `SCL (GPIO 5)` to GPIO output and toggle 9 clock pulses at 100 kHz followed by a `STOP` condition before re-initializing `I2C0`.

## 6. Slot Allocation & Hybrid Architecture (Unlimited Credentials + Hardware Root of Trust)
To pass both **Unlimited Non-Resident Keys (`rk=false`)** and **Hardware-Isolated Resident Keys (`rk=true`)** on `webauthn.io`:
- **Slot 0 (Hardware Master Secret / Wrapping Key):** Secret key locked inside `ATECC608B` (never readable). Used via `ATCA_SHA (HMAC mode)` / `ATCA_HMAC` to authenticate & wrap unlimited non-resident credentials, or to encrypt wrapped private keys.
- **Slots 1..14 (14 Dedicated Hardware ECC P-256 Private Key Slots):** Configured as `KeyType = P-256 (0x04)`, `IsSecret = 1`, `WriteConfig = GenKey`. Used for pure hardware-isolated Resident Keys (`rk=true`, Passkeys) where `ATCA_GENKEY` generates the key pair inside the slot and `ATCA_SIGN` signs `SHA256(authenticatorData || clientDataHash)` directly inside the chip.
- **Slot 15:** Device Attestation ECC P-256 Private Key (for `packed` self/basic attestation).
- **Counter 0:** Hardware Monotonic Counter (up to 2,097,151 increments) mapped directly to `authenticatorData.signCount` (converted from 4-byte Little-Endian from ATECC608B to 4-byte Big-Endian for CTAP2), completely eliminating QSPI Flash wear during login!

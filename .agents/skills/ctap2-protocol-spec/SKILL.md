---
name: ctap2-protocol-spec
description: >-
  Byte-level reference specification for CTAPHID 64-byte framing, CTAP2 authenticator
  commands, Canonical CBOR keys, authenticatorData layout, COSE_Key format, and ASN.1 DER
  ECDSA signature encoding. Activate this skill whenever implementing or debugging USB HID
  FIDO2 transport, CBOR encoding/decoding, MakeCredential, GetAssertion, or GetInfo.
---

# CTAPHID & CTAP2 Exact Byte-Level Specification

## 1. USB HID Report Descriptor (FIDO Alliance Standard)
Must use exact 34-byte FIDO Alliance descriptor:
- Usage Page: `0xF1D0` (`0x06, 0xD0, 0xF1`)
- Usage: `0x01` (`0x09, 0x01`)
- Input Report: 64 bytes (`0x95, 0x40`, `0x75, 0x08`, `0x81, 0x02`)
- Output Report: 64 bytes (`0x95, 0x40`, `0x75, 0x08`, `0x91, 0x02`)

## 2. CTAPHID 64-Byte Packet Framing
- **Broadcast CID:** `0xFFFFFFFF`
- **Initialization Packet (64 bytes):**
  - Bytes `0..3`: `CID` (4 bytes)
  - Byte `4`: `CMD` (Bit 7 MUST be `1`, e.g., `0x86` = INIT, `0x81` = PING, `0x90` = CBOR, `0x88` = WINK, `0x91` = CANCEL, `0xBB` = KEEPALIVE, `0xBF` = ERROR)
  - Bytes `5..6`: `BCNT` (2 bytes, **Big-Endian** total payload length)
  - Bytes `7..63`: First `57 bytes` of payload (pad unused bytes with `0x00`)
- **Continuation Packet (64 bytes):**
  - Bytes `0..3`: `CID` (4 bytes)
  - Byte `4`: `SEQ` (`0x00` to `0x7F`, Bit 7 MUST be `0`)
  - Bytes `5..63`: Next `59 bytes` of payload (pad unused bytes with `0x00`)
- **`CTAPHID_INIT (0x86)` Response (17 bytes payload):**
  - `8B Nonce (echoed)` + `4B Allocated CID` + `1B Protocol Version (2)` + `3B Device Version (1,0,0)` + `1B Capabilities (0x05 = CAP_WINK | CAP_CBOR)`

## 3. `authenticatorData` Binary Structure (Big-Endian)
- Bytes `0..31` (32B): `rpIdHash = SHA256(rp.id)`
- Byte `32` (1B): `flags`:
  - Bit 0 (`0x01`): `UP` (User Present)
  - Bit 2 (`0x04`): `UV` (User Verified)
  - Bit 6 (`0x40`): `AT` (Attested credential data included — set in `MakeCredential`)
- Bytes `33..36` (4B): `signCount` (**32-bit Big-Endian** unsigned integer!)
- **(Only if `AT` flag set in `MakeCredential`):**
  - `16B AAGUID`
  - `2B Credential ID Length L` (**Big-Endian**)
  - `L bytes Credential ID`
  - `COSE_Key` encoded in Canonical CBOR Map (5 items, sorted in **RFC 7049 §3.9 Canonical CBOR bytewise lexicographical order of encoded keys**:
    1. Key `1` (encoded `0x01`): `2` (`kty = EC2`)
    2. Key `3` (encoded `0x03`): `-7` (`alg = ES256`, encoded `0x26`)
    3. Key `-1` (encoded `0x20`): `1` (`crv = P-256`)
    4. Key `-2` (encoded `0x21`): `32B X-coord` (`0x58, 0x20, ...`)
    5. Key `-3` (encoded `0x22`): `32B Y-coord` (`0x58, 0x20, ...`)).

## 4. ECDSA Signature Encoding Rule (ASN.1 DER)
WebAuthn browsers REJECT raw 64-byte `(R || S)` signatures! All `MakeCredential` and `GetAssertion` signatures MUST be encoded in strict **ASN.1 DER** format:
- `0x30` + `TotalLen` + `0x02` + `LenR` + `[0x00 if R[0] >= 0x80]` + `R (leading zeros stripped, keeping at least 1 byte 0x00 if all zero)` + `0x02` + `LenS` + `[0x00 if S[0] >= 0x80]` + `S (leading zeros stripped, keeping at least 1 byte 0x00 if all zero)`.
- The message signed by ECDSA-SHA256 is the SHA-256 digest of: `authenticatorData_bytes || clientDataHash_32bytes`.

## 5. Browser Compatibility & CTAP2 Command Nuances (Chrome / Edge / Firefox on `webauthn.io`)
1. **Silent Pre-Flight Probing (`up: false` in `GetAssertion` / `excludeList` in `MakeCredential`):**
   - Browsers routinely send a silent `authenticatorGetAssertion` with `options.up = false` to check if an `allowList` credential exists before prompting the user!
   - If `up = false`: DO NOT blink LED or wait for `BOOTSEL` button! Immediately check credential match and return `CTAP2_OK (0x00)` (or `CTAP2_ERR_NO_CREDENTIALS (0x2E)` if not found).
2. **`excludeList` Pre-Check in `MakeCredential`:**
   - If any credential in `excludeList` already belongs to this authenticator for `rp.id`, wait for User Presence (`BOOTSEL` press) FIRST, then return `CTAP2_ERR_CREDENTIAL_EXCLUDED (0x19)` (per FIDO2 privacy rule so websites cannot silently probe credential existence without user interaction).
3. **`CTAPHID_KEEPALIVE (0xBB)` Timing:**
   - Whenever waiting > 100 ms (either waiting for `BOOTSEL` User Presence or waiting for `ATECC608B` `GenKey`/`Sign`), send `CTAPHID_KEEPALIVE` (`0xBB`) every `100 ms` with payload:
     - `0x01` (`STATUS_PROCESSING`) while computing crypto / waiting for `ATECC608B`.
     - `0x02` (`STATUS_UPNEEDED`) while waiting for the user to press `BOOTSEL`.
4. **Transaction Timeout & `CTAPHID_CANCEL (0x91)`:**
   - Non-init commands on a DIFFERENT `CID` while busy MUST receive `CTAPHID_ERROR (0xBF)` with `ERR_CHANNEL_BUSY (0x06)` immediately.
   - If a started multi-packet frame does not receive its next continuation packet within `500 ms`, abort and return `ERR_MSG_TIMEOUT (0x05)`.
   - If `CTAPHID_CANCEL (0x91)` arrives on the active `CID` during `STATUS_UPNEEDED`, abort waiting immediately and return `CTAP2_ERR_KEEPALIVE_CANCEL (0x2D)`.

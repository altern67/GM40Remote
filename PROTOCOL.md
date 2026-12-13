# Hughes & Kettner GrandMeister Deluxe 40 — MIDI & SysEx Protocol Reference

This document specifies the proprietary MIDI / System Exclusive (SysEx) protocol used by **GM40Remote** to communicate with the **Hughes & Kettner GrandMeister Deluxe 40** amplifier over ALSA MIDI.

---

## 1. General SysEx Frame Structure

All SysEx messages follow the standard Hughes & Kettner framing:

```text
F0 00 20 44  00 10 00 [DIR]  00 [CMD]  [PAYLOAD...]  [CHECKSUM]  F7
```

| Byte Index | Hex Value | Description |
| :--- | :--- | :--- |
| `0` | `0xF0` | SysEx Start |
| `1..3` | `00 20 44` | Hughes & Kettner Manufacturer ID |
| `4..6` | `00 10 00` | Device Family / Product Header |
| `7` | `0x09` / `0x0A` | **Direction / Endpoint ID**:<br>• `0x09` = Host PC / Remote Software (TX)<br>• `0x0A` = GrandMeister Deluxe 40 Amplifier (RX) |
| `8` | `0x00` | Reserved |
| `9` | `[CMD]` | Command Type (see Section 3) |
| `10 .. N-3` | `[PAYLOAD]` | Command-specific data |
| `N-2` | `[CHECKSUM]` | 7-bit XOR Checksum (see Section 2) |
| `N-1` | `0xF7` | SysEx End |

---

## 2. Data Encoding & Checksum Calculation

### 2.1. 14-Bit Parameter Encoding (Values `0..255`)
Continuous parameters (`0..255`) are split into two 7-bit MIDI data bytes (`MSB` and `LSB`):
* **Encode (`value255` -> `MSB`, `LSB`)**:
  ```cpp
  uint8_t msb = (value255 >> 7) & 0x7F;
  uint8_t lsb = value255 & 0x7F;
  ```
* **Decode (`MSB`, `LSB` -> `value255`)**:
  ```cpp
  int value255 = (msb * 128) + lsb; // clamped to 0..255
  ```

### 2.2. XOR Checksum Algorithm
Every frame (except 12-byte `0x4F` ACK/NAK replies) includes a 7-bit XOR checksum at index `len - 2`:
```cpp
uint8_t computeChecksum(const uint8_t *data, int startIdx /* 4 */, int endIdx /* len - 3 */) {
    uint8_t xorSum = 0x14;
    for (int i = startIdx; i <= endIdx; ++i) {
        xorSum ^= data[i];
    }
    return xorSum & 0x7F;
}
```

---

## 3. Command Types (`Byte 9`)

| Command | Length | Direction | Description |
| :--- | :--- | :--- | :--- |
| `0x00` | 15 bytes | PC → Amp | Request single preset or Edit Buffer dump |
| `0x01` | 12 bytes | PC → Amp | Request full 128-preset dump (`F0 00 20 44 00 10 00 09 00 01 0C F7`) |
| `0x04` | 15 bytes | Bidirectional | Write / Report single parameter in Edit Buffer |
| `0x10` | 12 bytes | PC → Amp | Request global system configuration (`F0 00 20 44 00 10 00 09 00 10 1D F7`) |
| `0x40` | 47 bytes | Bidirectional | Write / Report full single preset (Flash slot or Edit Buffer) |
| `0x41` | 4108 bytes | Amp → PC | Full 128-preset memory dump (`10 + 128 × 32 + 2` bytes) |
| `0x4F` | 12 bytes | Amp → PC | Flash write acknowledgment (`Byte 10 == 0x7F` = ACK, else NAK) |
| `0x50` | 14 bytes | Bidirectional | Global system flags (Global Power Soak, Global EQ, Mute states) |

---

## 4. Parameter IDs (`Command 0x04` — 15-Byte Frame)

Frame layout:
`F0 00 20 44 00 10 00 [09|0A] 00 04 [PARAM_ID] [MSB] [LSB] [CHECKSUM] F7`

| `PARAM_ID` (Dec / Hex) | Parameter Name | Value Range / Mapping |
| :--- | :--- | :--- |
| `1` (`0x01`) | Modulation Intensity | `0..255` |
| `4` (`0x04`) | Delay Time | `0..255` (`ms = round(51 + (val / 2) * 1309 / 127)`, range `51..1360 ms`) |
| `9` (`0x09`) | Global Mute | `0` = OFF, `127` (`> 0`) = ON |
| `12` (`0x0C`) | Modulation Type & Rate | `0..255`:<br>• `type = val / 64` (`0`=Chorus, `1`=Flanger, `2`=Phaser, `3`=Tremolo)<br>• `rate = (val == 255) ? 63 : (val % 64)` (`0..63`) |
| `21` (`0x15`) | Bass | `0..255` |
| `22` (`0x16`) | Mid | `0..255` |
| `23` (`0x17`) | Treble | `0..255` |
| `24` (`0x18`) | Resonance | `0..255` |
| `25` (`0x19`) | Presence | `0..255` |
| `27` (`0x1B`) | Delay Feedback | `0..255` |
| `28` (`0x1C`) | Delay Level | `0..255` |
| `29` (`0x1D`) | Reverb Level | `0..255` |
| `30` (`0x1E`) | Power Soak | `0` = No Speaker, `32` = 1W, `64` = 5W, `96` = 20W, `124..127` = 40W |
| `31` (`0x1F`) | Preamp Channel | `0` = Clean, `42` = Crunch, `84` = Lead, `126` = Ultra |
| `52` (`0x34`) | Modulation Switch | `0` = OFF, `127` (`> 0`) = ON |
| `53` (`0x35`) | Delay Switch | `0` = OFF, `127` (`> 0`) = ON |
| `54` (`0x36`) | Reverb Switch | `0` = OFF, `127` (`> 0`) = ON |
| `55` (`0x37`) | FX Loop Switch | `0` = OFF, `127` (`> 0`) = ON |
| `56` (`0x38`) | Gain | `0..255` |
| `57` (`0x39`) | Volume | `0..255` |
| `63` (`0x3F`) | Noise Gate Switch | `0` = OFF, `127` (`> 0`) = ON |
| `64` (`0x40`) | Channel Boost Switch | `0` = OFF, `127` (`> 0`) = ON |

---

## 5. Single Preset & Edit Buffer Layout (`Command 0x40` — 47 Bytes)

### 5.1. Target Address (`Bytes 10..12`)
* **Flash Memory Slot (`0..127`)**: `00 00 [SLOT_INDEX]` (writes permanently to flash; amplifier replies with `0x4F` ACK).
* **Active Edit Buffer (Temporary)**: `7F 7F 00` (updates live sound without writing to flash).

### 5.2. Parameter Payload (`Bytes 13..44`)

| Byte Offset | Field | Encoding |
| :--- | :--- | :--- |
| `13..14` | Gain | 14-bit (`0..255`) |
| `15..16` | Bass | 14-bit (`0..255`) |
| `17..18` | Mid | 14-bit (`0..255`) |
| `19..20` | Volume | 14-bit (`0..255`) |
| `21..22` | Treble | 14-bit (`0..255`) |
| `23..24` | Resonance | 14-bit (`0..255`) |
| `25..26` | Presence | 14-bit (`0..255`) |
| `27..28` | Reverb Level | 14-bit (`0..255`) |
| `29..30` | Delay Level | 14-bit (`0..255`) |
| `31..32` | Delay Time | 14-bit (`0..255`) |
| `33..34` | Delay Feedback | 14-bit (`0..255`) |
| `35..36` | Modulation Intensity | 14-bit (`0..255`) |
| `37..38` | Modulation Type & Rate | 14-bit (`0..255`) |
| `39..42` | Reserved | `00 00 00 00` |
| `43` (`qqByte`) | Noise Gate Bitfield | Bit 0 (`0x01`): Noise Gate (`1` = ON, `0` = OFF) |
| `44` (`rrByte`) | Channel, Boost, FX Loop, Soak | • Bits `0..1` (`rr & 0x03`): Channel (`0`=Clean, `1`=Crunch, `2`=Lead, `3`=Ultra)<br>• Bit `2` (`0x04`): Channel Boost (`1` = ON)<br>• Bit `3` (`0x08`): FX Loop (`1` = ON)<br>• Bits `4..6` (`(rr >> 4) & 0x07`): Power Soak (`0`=No Sp, `1`=1W, `2`=5W, `3`=20W, `4`=40W) |
| `45` | Checksum | XOR `0x14` over bytes `4..44` (`& 0x7F`) |
| `46` | End | `0xF7` |

---

## 6. Full 128-Preset Dump (`Command 0x41` — 4108 Bytes)

Triggered by sending `F0 00 20 44 00 10 00 09 00 01 0C F7`.
* **Bytes `0..9`**: `F0 00 20 44 00 10 00 0A 00 41`
* **Bytes `10..4105`**: 128 consecutive blocks of **32 bytes** each (`startIndex = 10 + i * 32`). Each 32-byte block has the exact same relative offsets (`+0` to `+31`) as bytes `13..44` in Section 5.2 (note: preset names are not stored in the amplifier hardware and are maintained in `.gm40` files on disk).
* **Byte `4106`**: Checksum (`XOR 0x14` over bytes `4..4105` `& 0x7F`).
* **Byte `4107`**: `0xF7`.

---

## 7. Global System Configuration (`Command 0x50` — 14 Bytes)

Frame layout: `F0 00 20 44 00 10 00 [09|0A] 00 50 [GLOBAL_FLAGS] [MUTES_BYTE] [CHECKSUM] F7`

* **`GLOBAL_FLAGS` (Byte 10)**:
  * Bit `0` (`0x01`): `0` = Global Power Soak **ON**, `1` = Per-Preset Power Soak
  * Bit `1` (`0x02`): `0` = Global Power Amp EQ **ON**, `1` = Per-Preset EQ
* **`MUTES_BYTE` (Byte 11)**:
  * Bit `0` (`0x01`): Global Mute (`1` = Muted)
  * Bit `1` (`0x02`): Delay Mute (`1` = Muted / OFF)
  * Bit `2` (`0x04`): Reverb Mute (`1` = Muted / OFF)
  * Bit `3` (`0x08`): Modulation / FX Mute (`1` = Muted / OFF)

---

## 8. Behavioral Notes & Quirks

1. **Echo Confirmation (`0x04`)**: Whenever the host sends a `0x04` parameter change, the GrandMeister 40 echoes back the same `0x04` message (with endpoint `0x0A`) ~20 ms later. `Gm40MidiController` filters echoes matching `m_lastTxParamId` within a `150 ms` window while still accepting physical front-panel turns.
2. **Channel Switch Behavior**: Sending parameter `31` (`0x1F`) alone causes the amp to reset Gain/Volume/EQ to channel defaults and broadcast a 47-byte `0x40` Edit Buffer dump. To preserve user EQ and FX while switching channels in the UI, `GM40Remote` sends a full `0x40 7F 7F 00` Edit Buffer frame with configurable Gain/Volume compensation (default `50%`).
3. **Program Change**: Standard MIDI Program Change (`0xCn [0..127]`) is used for live preset switching on the configured MIDI channel (`1..16` or OMNI).

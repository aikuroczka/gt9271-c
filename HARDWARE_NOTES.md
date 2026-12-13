# GT9271 Hardware Notes

Empirical findings from driver development on Rev.00 silicon with an 800×480 panel. These observations supplement the datasheet and take precedence where they conflict.

**Tested on:** GT9271 Rev.00, EastRising ER-TFTM090-2 assembly, 800×480 capacitive panel, several MCU and commnication configurations
- Arduino/AVR host with hardware I2C at 100/400 kHz.
- Arduino/AVR host with bit-banged I2C at 1/100 kHz.
- TI C2000 host with hardware I2C at 400 kHz
- TI C2000 host with bit-banged I2C at 100 kHz

---

## Datasheet Contradictions

### ESD Check Register (0x8041)

§6.2a places this register in the "Write Only" section, but hardware confirms it is readable:

```
Write 0xAA → Read back 0xAA
```

The driver implements write-then-readback verification. The datasheet wording likely means the device only reads it internally, not that the host cannot.
Testing showed that writting `0xAA` does return the same. If the return is not the same, this is considered an error.

### Config Version Normalization

§6.2b states version `0x00` "initializes the version number to 'A'." Confirmed: writing `0x00` to `0x8047` results in `0x41` ('A') on readback. The underlying logic for when this normalization occurs is undocumented.

### Config Fresh Flag (0x8100)

Writing `0x01` triggers config application. The register resets to `0x00` after the device processes it. This is expected behavior but worth noting: a readback of `0x01` immediately after writing indicates the config has not yet been applied.

### I2C Read Protocol

Datasheet image indicates to perform *STOP then START:* but text claims to perform *Repeated START:*
Both transaction styles have been tested and work for reading registers:

- **STOP then START:** Write register address, STOP, START, read data, STOP
- **Repeated START:** Write register address, repeated START, read data, STOP

The driver pushes this nuanced aspect to the user within the i2c_read PAL implementation but the current suggestion leans toward *Repeated START:*.
The test conditions showed either method works, at least on this specific version of the silicon.

---

## Verified Behaviors

### Configuration Writes

**Chunked writes work.** The GT9271 accepts config data split across multiple I2C transactions with separate STOP conditions:

- 31-byte chunks (6 transactions) — verified
- 93-byte chunks (2 transactions) — verified
- Full 186-byte single transaction — verified

The device does not require atomic config writes.

**Reserved fields are stable.** A full readback after writing the config matches the source array for all bytes except:
- Index 0 (Config_Version) — normalized to 'A'
- Index 185 (Config_Fresh) — resets to 0

All other fields, including those marked "Reserved" in §6.2b, retain their written values.

**Checksum algorithm confirmed.** Register `0x80FF` holds the two's complement of the byte sum spanning `0x8047` through `0x80FE`:

```c
sum = 0;
for (i = 0; i < 184; i++) {
    sum += config[i];
}
checksum = (0x100 - (sum & 0xFF)) & 0xFF;
```

For the reference 800×480 config: sum = 5298, checksum = 0x4E. Matches byte at `0x80FF`.

### Touch Data

**Track IDs are dense and 0-based.** The device assigns IDs 0 through (touch_count - 1) in order of first contact. When a touch is released, its ID becomes available for reuse by the next touch.

Observed ordering: register block order is not guaranteed to match track ID order. After releasing touch 0 and touching again, the block may contain [1, 0] rather than [0, 1].

**Status register layout (0x814E):**

| Bit | Field |
|---|---|
| 7 | Data ready flag |
| 6 | Large area detect |
| 5 | Reserved |
| 4 | Have key |
| 3:0 | Touch count (0–10) |

**Touch record layout (8 bytes per point, starting at 0x814F):**

| Offset | Field |
|---|---|
| 0 | Track ID |
| 1–2 | X coordinate (little-endian) |
| 3–4 | Y coordinate (little-endian) |
| 5–6 | Touch size |
| 7 | Reserved |

### Resolution Registers

Registers `0x8146`–`0x8149` report panel resolution in pixels. Values are influenced by the config blob and should be read **after** config is applied and verified.

For the reference panel: X = 800, Y = 480.

---

## Unreliable or Untested Behaviors

### Touch Count Register (0x804C)

Lowering the touch count from 10 to a smaller value works and takes effect immediately. **Raising it back is unreliable.** After setting the count to 1, writing it back to 10 did not apply without bypassing config verification.

Having a lower touch count on the driver also results in perhaps undesired behavior. For the case where the max touch is set to 0:
If two finger are touching it will only report the first finger to touch. Once the first finger is removed, the second finger will automatiically become a `new` touch 0.
The design choice was made that the software filter approach leads to a more predictable behavior. 

The driver does not modify this register. The config blob sets it at write time. Changing it at runtime is not recommended. Further resoning in next point.

### Solidified Config Rejects Lower Versions Unconfirmed

During testing for modifying the touch count register on runtime, it was found that the following initialization failed to write the original config. The assumption is the device refuses writes with a lower version byte. The version comparison logic is not fully documented. The test proceeded as follows.

1. Write original config with version = `0x00` -> RAW check passes
2. Write modified config where only version, max touch, and crc are modified -> Functional
3. Reinit and try to write original config -> RAW check fails, config not applied

To remedy this, the initial config write and RAW check were skipped and the modified config, using the `A` version was rewritten. This was followed with a full reboot, and then the original config was rewritten with version `0x00`. This succedded in reseting to the original state.

Without further testing or documentation, it is not currently recommended to modify the individual config registers and to use the provided manufacturers config.

### Init Timing Margins

The driver implements the full T1–T7 delay sequence from the datasheet power-on diagram, totaling approximately 215 ms. Shortened delays have not been tested; the documented minimums should be treated as hard requirements.

---

## Configuration Blob Requirements

**Length:** Exactly 186 bytes (`0x8047` through `0x8100` inclusive).

**Checksum:** Two's complement of the byte sum over indices 0–183, stored at index 184.

**Fresh flag:** Index 185 should be `0x01` to trigger config application.

**Version:** Index 0 may be `0x00` (normalizes to 'A') or any ASCII letter 'A'–'Z'. Higher versions may block overwrites with lower versions.

**Panel-specific data:** The blob contains calibrated thresholds, channel mappings, and frequency settings for one physical panel. Using a config from a different panel will produce incorrect coordinates, missed touches, or no response.

The library ships no configuration. Obtain one from your module vendor or generate it with the Goodix configuration tool.

---

## Register Map Clarifications

| Register | Datasheet Notes |
|---|---|
| 0x8040 | Command register. Write-only. Used for sleep (0x05), ESD check, software reset. |
| 0x8041 | ESD check. Listed as write-only but readable. Write 0xAA, read back to verify. |
| 0x8047–0x8100 | Config block. Read/write. Requires valid checksum at 0x80FF. |
| 0x804C | Touch count. Set by config blob. Runtime changes unreliable. |
| 0x814E | Status. Read to check data flag and touch count. Write 0x00 to clear. |
| 0x814F–0x819D | Touch data. 10 records of 8 bytes each. Active touches are packed at the start. |
| 0x8146–0x8149 | Resolution. Read after config applies. Little-endian 16-bit values. |

---
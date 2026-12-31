# smart_hive

Firmware for two sensor nodes of a bee hive, both round a Microchip **ATSAME51J18A**
(Cortex-M4F, 256 KiB flash, 128 KiB RAM) and both on CAN at 500 kbit/s:

- **scale** weighs the hive - four load cells on an AD7124 over SPI - and measures the air in
  it: CO2 (SCD40), temperature and humidity (SHT30), pressure (BMP384) and VOC (SGP40, measured
  with the SHT30's temperature and humidity), on three I2C buses with a switched supply each.
- **frame** reads the brood nest's temperature profile: three I2C buses, each with a TCA9548A
  switch and two probes of five sensors behind it, and a switched supply a bus.

A node announces itself on the bus until a coordinator adopts it onto a channel
(`src/Adopt.hpp`, `src/Adoptee.hpp`), then answers every message with id 0 with its packet
(`src/Scale.hpp`, `src/Frame.hpp`), serialized with aglio and cut into CAN frames
(`src/CanPacket.hpp`). The scale also takes and returns its four calibration factors
(`src/Calib.hpp`), kept in the last two flash blocks.

There is **no bootloader** at the moment. The CAN bootloader this firmware had, and the part of
its protocol the running application answered (discovery, type, reset and "enter bootloader"
on CAN id 1), were taken out and are to be written anew. An image sits at the start of flash
and is written with a debug probe.

## Hardware

The boards: [smart_hive_hw](https://github.com/dominicpoeschko/smart_hive_hw) (KiCad).

Common to both boards: 8 MHz crystal on XOSC0, FDPLL0 to 120 MHz; CAN0 on PA24/PA25, clocked
from the crystal; LED on PB01; RTT logging over SWD.

| SERCOM | SDA / SCL | supply switch | scale | frame |
| --- | --- | --- | --- | --- |
| 2 | PA12 / PA13 | PB11 (scale, on when low), PB15 (frame) | "CO2": SCD40 | bus 1 |
| 1 | PA16 / PA17 | PA18 | "VOC": SGP40 | bus 2 |
| 3 | PA22 / PA23 | PA21 | "climate": SHT30, BMP384 | bus 3 |

The scale's AD7124 is on SERCOM4: DIN PB12, SCLK PB13, CS PB14, DOUT PB15. A frame bus carries
a TCA9548A at 0x70; a probe takes two of its channels, with sensors at 0x4B and 0x4A behind the
first and 0x4B, 0x4A and the SHT30 at 0x44 behind the second (`Frame::SpikeLayout`).

## Building

    just                 # the recipes, with examples
    just build           # scale_release_log
    just build-all       # all eight variants, warning-free
    just flash frame_release_log && just log frame_release_log

Targets are `scale_` and `frame_` times `debug`, `release`, `release_log` and `sanitize`.

The dependencies are no longer submodules. `Kvasir_SDK`, `chip_atsame51` and `kvasir_devices`
are sibling checkouts by default, `$KVASIR_ROOT` / `$CHIP_ROOT` / `$KVASIR_DEVICES_ROOT` (or
`just chip_root=... build`) point somewhere else, and with none of them `CMakeLists.txt` clones
all three with FetchContent. aglio comes in through the SDK's uc_log; recreated_goon is gone, because
aglio reflects an aggregate by itself and nothing generates type descriptors any more.

## Flash layout

| | |
| --- | --- |
| application | 0x00000, 240 KiB |
| scale's calibration | 0x3C000, 16 KiB |

The calibration is a `Kvasir::Flash::CellStore` on `Kvasir::Nvm::Region` over two NVMCTRL
blocks (8 KiB each, the unit it erases): a store survives a power cut at any moment, and a
store the controller refuses is retried by itself. Its cells' CRC-32 runs on the DMAC's CRC engine
(`Kvasir::DmaCrc::Dmac`, named in `src/HWConfigCommon.hpp`), as the CAN frames' CRC-16 does.
`linker/app.ld` is this project's because the chip's own script does not leave that range out
of the image; both firmwares use it.
Calibrations stored by firmware before the CellStore (one record at 0x3E000) are not read:
a scale starts with factors 1 and has to be calibrated again.

## Source

| | |
| --- | --- |
| `scale.cpp`, `frame.cpp` | the two `main()`s: the board's manager, handed to `MainImpl` |
| `MainImpl.hpp` | the loop both share: CAN filters, watchdog, adoption, report on id 0, LED |
| `Common.hpp` | serial number, product type, `Watchdog` |
| `Adopt.hpp`, `Calib.hpp` | the CAN messages of adoption and of calibration |
| `Adoptee.hpp` | the node's side of adoption; `Adopt::ChannelState` is its logic, tested by `static_assert` |
| `CanPacket.hpp` | aglio frames over CAN messages, and the longest frame a type makes (`MaxFrameSize`) |
| `Packet.hpp`, `Scale.hpp`, `Frame.hpp` | what goes over the wire |
| `ScaleSensorManager.hpp` | the scale: AD7124, three sensor buses, calibration |
| `SpikeManager.hpp` | the frame: three buses of ten probe sensors behind a switch |
| `Chips.hpp` | chip descriptions `kvasir_devices` does not have |
| `Mean.hpp`, `Supply.hpp` | `WindowMean`; a GPIO-switched supply and `SensorBus` |
| `HWConfigCommon.hpp`, `HWConfigScale.hpp`, `HWConfigFrame.hpp` | clocks, pins, peripheral configs |
| `ApplicationConfigScale.hpp`, `ApplicationConfigFrame.hpp` | the driver instances and `Startup` |

## What changed with the move to the current SDK

The firmware was written against an older Kvasir with its own device drivers. Ported:

- **The sensors** run on the `kvasir_devices` I2C engine: a `Bus` per wire, a `PowerRail` per
  supply in place of `I2CPowerManager`, `MuxGate`s in place of `I2CMux`. `src/Chips.hpp` holds
  the three descriptions the library does not have - the BMP384, an SGP40 that is given the
  temperature and humidity to compensate with, and the probes' sensors (SHT3x protocol at 0x4A
  and 0x4B, which the library's `Sht3x` does not list).
- **The AD7124** is `Kvasir::SPI::Ad7124` with the register values of the hand-written driver
  (`static_assert`ed in `src/ScaleSensorManager.hpp`). New with it: at a gain above 1 the
  driver runs the part's internal calibration at every bring-up, which the old one never did,
  so raw codes sit on a slightly different offset and scale than a stored calibration was
  taken with. **Check the calibration on a real scale before trusting weights.**
- **The weight mean** (`src/Mean.hpp`) adds in 64 bits. The old one summed 512 codes of 24 bits
  in an `int32_t`.
- **The BMP384** scales its coefficient P11 by 2^65 as the data sheet's appendix 9.1 says; the
  old driver used 2^64. The term is small.
- **CAN filters**: the configs said `fiterSize`, which the driver never read; it is
  `filterSize` now and is honoured.

## What changed after the port

Bugs of the old sources, fixed:

- **A frame with every sensor working could not report.** Its packet is 210 bytes and was
  packed into a fixed 192-byte buffer; failing that was an `assert`, which halts. Buffers are
  now sized from the type (`CanPacket::MaxFrameSize`), and a failed send returns and is logged.
- **Sending blocked for ever** when the CAN TX FIFO did not drain (no other node, bus-off). It
  gives up after 100 ms.
- **A node whose channel was given to another node** set its channel to 0 instead of giving it
  up, and would then have reported on id 0, the coordinator's "report now".
- **A node on a quiet bus never asked for adoption**: its random generator was only seeded by
  the first CAN message. It is seeded at start, from the serial number, so nodes powered
  together do not ask in step either.
- **The receive buffer dropped bytes one message early** (`<=` for `<`), with one byte to spare
  for the adoption command as it happened to be.
- **Channels** outside 1..0x7FF are refused; they would have been sent as extended ids.
- **The watchdog** used to be enabled by the bootloader and fed only when a CAN message came
  in, so a silent bus reset a healthy node. The application enables it (8 s) and feeds it every
  pass of the loop.
- **The adoption timeout** (reset after a minute without a channel) was counted from the start,
  so losing the channel later was an immediate reset. It counts from the loss.
- **Calibration factors** that are NaN or infinite are refused instead of stored.
- **The BMP384's temperature** has a plausibility window like the pressure; a corrupt frame
  could make the conversion to an integer undefined.

**Two things the receiving side has to follow:**

- `Scale::Data::weight` is an `optional<float>` now, empty for the first 25 s or so, until all
  four means have a full window. It used to be a plain `float` that started at 0 and crept up.
  (The member `raw_weights` is `rawWeights`; aglio does not send names.)
- Nothing answers on CAN id 1 any more.

The mean itself is an integer now, rounded to the nearest code, rather than a `double` the
single-precision FPU had to have emulated.

## Status

Everything builds, warning-free, and what can be tested without a board is tested at compile
time (`static_assert`s on the adoption logic, the mean, the SGP40 tick conversion, the AD7124
register values and the frame sizes; the sizes were also measured with aglio on the host).
**None of it has run on a board since the port**: the clock tree, pin multiplexing and
interrupt tables of `chip_atsame51` were checked against the data sheet, the register values
of the AD7124 against the old driver, the watchdog against the data sheet's chapter 20, and
that is all.

## License

MIT, see [LICENSE](LICENSE).

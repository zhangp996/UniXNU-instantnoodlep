# In2020Input — IN2020 touch bring-up diagnostic (stage 1/2)

Board: OnePlus 8 Pro (IN2020, `instantnoodlep`), SM8250/kona.
Source of every board fact: `dts/instantnoodlep.dts` (`&i2c_touch`,
`touchpanel@48`) and the SoC dtsi `dts/sm8250.dtsi` (`i2c_touch`,
`tlmm`).

## What the board describes

| Item | Value | Source |
| --- | --- | --- |
| Controller | Samsung S6SY791 (`compatible = "sec-s6sy791"`) | device DT |
| Bus | GENI I2C `i2c@a94000`, `compatible = "qcom,i2c-geni"`, reg 0xa94000+0x4000, GIC SPI 358 | SoC dtsi |
| I2C address | 0x48 | device DT `reg` |
| IRQ | TLMM GPIO 39, flags 0x2008 | device DT `interrupts`/`irq-gpio` |
| Reset | TLMM GPIO 38, active low | device DT `reset-gpio` |
| Touch matrix | 17 TX x 38 RX, up to 10 contacts | device DT |
| Coordinates | panel 0x59f x 0xc60 (1439x3168) | device DT |
| Pad block | `tlmm: pinctrl@f000000`, `compatible = "qcom,kona-pinctrl"`, stride 0x1000 | SoC dtsi |

## What this stage does

`TouchDiag.c` is compiled by `scripts/build-in2020-input.py` against the tree's
own `pe_kprintf.o.json` compile record and force-loaded into the kernel through
`CONFIG_XNU_EXTRA_LD_ARCHIVES`. `patches/xnu/zzz-in2020-input-diag.patch` calls
it weakly from `bsd_init()`, after `zzz-boot-progress.patch` has installed the
panel console.

| Boot argument | Behaviour |
| --- | --- |
| absent / `touch=0` | nothing runs |
| `touch=1` | device-tree resource check only: logs the S6SY791 node, the GENI I2C controller and the TLMM node properties. No MMIO. |
| `touch=2` | also maps the kona TLMM pad block read-only and logs `ctl`/`io` of GPIO 38 and GPIO 39 |

No I2C transfer, no chip identification, no reset pulse and no HID report is
performed. This is deliberate: it is safe for a boot-logo image and gives the
first `docs/porting/input` milestone (resource check) a console result.

## What is still missing (why this is not the touch driver)

1. **Sensor protocol.** The UniXNU catalog has no S6SY791 component; the only
   sensor is `ShengNovatekTouch` (NT36532 over GENI SPI). An S6SY791 driver
   needs its chip ID / frame protocol, which is not in the public catalog.
2. **I2C transport.** There is no SM8250 GENI I2C driver in the core
   (`QcomGeniSpi` is SPI); `package/GeniI2c.c` in the sheng reference is
   SM8550-specific. The board dtsi node also lacks `clocks`, `pinctrl-0` and
   `iommus`, so clock/pad/SMMU setup has to be added first.
3. **HID publish.** `ShengHidInput` exists, but its legacy builder is restricted
   to arm64 iOS 17 / IOHIDFamily 2031.120.4; the iOS 16.5 profile does not pin
   IOHIDFamily source, so the `native_touch_*` provider/ABI must be qualified
   against the 8796.122.4 kernelcache before a digitizer can be published.
4. **Power.** `porting.toml` records that the 2.8 V / 1.8 V touch rails are
   still PMIC phandles with no ported regulator nodes.

# OnePlus 8 Pro (IN2020, instantnoodlep)

SM8250 (kona) board repository for UniXNU. `board.toml` selects the shared
`sm8250` SoC source and the `ios-16.5-20F66` OS profile with nine components:
ArmDTPlatform, ArmCpu, SoftwareAES, XnuPrelink, DarwinBoot, QcomXnuUsbDebug,
KonaUfs, VerifiedRoot and VirtioMmioBlock. `porting.toml` carries the same
identity and 14 areas.

This repository is not the device template. `board.toml` has no `example` key,
which UniXNU reads as `false` (`scripts/unixnu/config.py`), so `build`,
`bootimg` and `release` do not refuse it. `configs/instantnoodlep_defconfig`
and `dts/instantnoodlep.dts` are the selected kernel configuration and device
tree, no `REQUIRED_` placeholder is left, and the DTS memory node is filled
rather than the template's zero range.

Follow [Port a device](https://unixnu.com/porting/) from input collection through publication. Complete the [driver adaptation checklist](https://unixnu.com/porting/drivers) before selecting board-dependent components.

## Platform seed secret

The package and data-seed workflows read the platform seed only from the repository
secret `UNIXNU_UNIQUE_CHIP_ID`; no workflow accepts it as a dispatch input, so the
value cannot appear in the Actions UI or the run metadata.

1. Open the repository on GitHub: Settings -> Secrets and variables -> Actions.
2. Choose **New repository secret**.
3. Set the name to `UNIXNU_UNIQUE_CHIP_ID` and the value to this device's platform
   seed, 8 hex digits. The seed is owner-held installation state: `porting.toml`
   records it in the configuration area, `board.toml` sets
   `[payload.adt] unique_chip_id = "required"`, and the build takes it from a
   local build input (`unixnu.local.toml [build] unique_chip_id`,
   `UNIXNU_UNIQUE_CHIP_ID` or `--unique-chip-id`).
4. Save. The package workflow fails before the build when the secret is missing or
   is not 8 hex digits.

The seed belongs to one device and is baked into the images. It is meant to stay
secret-only, but `porting.toml`, `configs/diagnostic.toml` and the
`.github/workflows/package.yml` header comment still carry the literal value in
this repository: 「待核对」.

## Open inputs

- `feeds.toml` still resolves the SoC source from the local sibling checkout
  `../UniXNU-sm8250-common`; publish it at a reviewed 40-character commit and
  replace the local entry (`porting.toml`, configuration area).
- `board.toml` has no `[firmware.image]`, and `proprietary-files.txt` carries
  only its header line with no entry, while the `porting.toml` firmware
  evidence describes it as the extracted-input list with versions and hashes:
  「待核对」.
- `.github/workflows/package.yml` still checks the firmware out into
  `../uefi-example` and its header comment calls the workflow the example's
  copy.
- Branch protection and the required `Porting record` check are not enabled;
  `docs/process.md` declares the interim branch and pull request flow.
- `package/` holds only `.gitkeep`. Board driver code is committed as ordinary
  files under `drivers/KonaUfs`, and this repository has no `.gitmodules`.
- All 26 `porting.toml` evidence entries are `kind = "source"`; there is no host
  or device evidence, so hardware boot, storage, display, input, GPU and USB
  results are 「待实测」.

`patches/xnu/series` lists the board patches in application order (the two
`component:QcomXnuUsbDebug` patches). `unixnu.lock` is committed; local
overrides stay in the ignored `local.toml` (`local.toml.example`). Shared
resources come from the selected SoC and component sources.

- [Device repository](https://unixnu.com/porting/device-repository)
- [Device tree](https://unixnu.com/porting/device-tree)
- [Component catalog](https://unixnu.com/reference/components)
- [Migration](https://unixnu.com/porting/migration)

`porting.toml` is the shared maintainer and agent record. Publish it with
`board.toml` and the `unixnu` topic. The central catalog workflow pins the
source and generates both language editions twice daily. See the [record guide](https://unixnu.com/porting/records)
and [UFS guide](https://unixnu.com/porting/ufs).

```sh
python3 scripts/porting-record.py check --device ../UniXNU-instantnoodlep
```

Run this command from UniXNU.

## Local builds and boot diagnosis

Copy `unixnu.example.toml` to `unixnu.local.toml` in the main checkout and fill
in device inputs using the [configuration reference](https://unixnu.com/reference/configuration#local-build-inputs).
Read [boot arguments](https://unixnu.com/xnu/boot-arguments#apply-arguments)
before changing the command line. Rebuild the payload and boot image after
argument changes. Use the [green-bar diagnosis](https://unixnu.com/guide/debugging#green-bar)
for stalls at loader handoff. Record the last confirmed stage and relevant logs.


## USB debug console (QcomXnuUsbDebug)

The board can carry the XNU console over the USB device port as a CDC-ACM
serial line, so `printf`, `IOLog`, `kprintf` and panic output are readable on a
host without a wired UART, a camera on the panel or a boot-time ADB/serial
adapter. The driver is the `QcomXnuUsbDebug` component
(`drivers/QcomXnuUsbDebug` in the UniXNU checkout, vendored from
<https://github.com/FFT-infra/QcomXnuUsbDebug>), selected in
`[components] include` and built as `build/qcom-usb-debug/libQcomXnuUsbDebug.a`
by `CONFIG_XNU_QCOM_USB_DEBUG=y`.

| item | value |
| --- | --- |
| serial (host side) | `QcomXnuUsbDebug` |
| VID:PID | `1209:316d` (m1n1 development IDs, not a product allocation) |
| log only | `qcom-usb-debug=1`, already in the formal `[payload] kernel_args` |
| log + host control | also add `qcom-usb-ctl=1` (status, bounded reboot, screenshot) |
| panic end marker | `QCOM PANIC END` (only after both queues drained) 「待实测」 |
| SoC profile | `drivers/QcomXnuUsbDebug/soc/Sm8250.h` (`QUD_SOC_NAME sm8250-instantnoodlep`) |

The module is built into the kernel (force-load), so it changes no prelink
component: the image keeps 30 prelinked components and collection slide
`-0xdcc000`. It requires firmware USB state (power, five USB clocks, HS PHY,
DEVICE role); this board keeps the vendor USB DXE disabled and relies on the
ABL fastboot gadget, and a refusal is reported as one status line
(`QCOM USB WORKER unavailable phase=… error=…`) on the panic screen.

Collect on the host (the collector owns the serial port; control clients use its
private Unix socket):

```sh
python3 -B drivers/QcomXnuUsbDebug/scripts/collect-xnu-usb.py \
  --serial QcomXnuUsbDebug --output <new-directory> \
  --wait 120 --seconds 0 --no-marker --control-socket
python3 -B drivers/QcomXnuUsbDebug/scripts/xnu_usb_control.py \
  --socket <new-directory>/usb-control.sock status
```

Design record, the SM8250-vs-SM8550 resource table, the patch status and the
firmware decision: `docs/usb-debug.md`. `porting.toml` keeps `boot-usbdbg.img`
as the image to flash and records that nothing was flashed in that round; the
formal command line carries `build-tag=in2020` and `configs/diagnostic.toml`
carries `build-tag=diag`, while `docs/usb-debug.md` records the earlier
`build-tag=usbdbg1` images. Enumeration, CDC throughput, log completeness,
panic drain and the control channel are 「待实测」.

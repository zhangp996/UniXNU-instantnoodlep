# Device template

Follow [Port a device](https://unixnu.com/porting/) from input collection through publication. Complete the [driver adaptation checklist](https://unixnu.com/porting/drivers) before selecting board-dependent components.

This template selects shared SM8550 and iPadOS 17.7.11 support. Complete the
hardware inputs before building.

## Platform seed secret

The package and data-seed workflows read the platform seed only from the repository
secret `UNIXNU_UNIQUE_CHIP_ID`; no workflow accepts it as a dispatch input, so the
value cannot appear in the Actions UI or the run metadata.

1. Open the repository on GitHub: Settings -> Secrets and variables -> Actions.
2. Choose **New repository secret**.
3. Set the name to `UNIXNU_UNIQUE_CHIP_ID` and the value to the device's platform
   seed, 8 hex digits (the value held for this IN2020 installation; it is in no
   repository).
4. Save. The package workflow fails before the build when the secret is missing or
   is not 8 hex digits.

The seed belongs to one device, is never committed and is baked into the images.

1. Copy this directory to `UniXNU-<device>` and read `AGENTS.md`.
2. Set the board name, description, firmware paths, and complete component selection. Add the shared `UniXNURamDiskDxe` and filesystem dependencies to the firmware DSC and FDF using the [firmware integration guide](https://unixnu.com/porting/uefi-firmware#required-integration).
3. Pin a reviewed SoC commit in `feeds.toml`.
4. Rename `configs/example_defconfig` and `dts/board.dts` for the board, then update `kernel.defconfig` and `device_tree.source`. Fill the DTS model, compatible values, memory map, CPU selection, and peripherals.
5. Pin the official firmware archive in `board.toml` `[firmware.image]` and list the extracted inputs and hashes in `proprietary-files.txt`; extracted firmware lives in no repository.
6. Set partition geometry and payload inputs from the device's records.
7. Match the identity in `porting.toml` to `board.toml`. Cover every selected component and dependency, with board-specific ownership paths, findings and completion criteria.
8. Enable the template CI workflows and require the `Porting record` check on the official device branch.
9. Set `example = false`, then run `scripts/package.sh --check --os <profile>` and fix what it reports. Commit the generated `unixnu.lock`; keep local overrides in the ignored `local.toml`.
10. Complete the shared [repository checklist](https://unixnu.com/porting/device-repository#completion), build and record results, then follow [publication](https://unixnu.com/porting/device-repository#publish). Add the **`unixnu` GitHub topic** and verify it appears in the repository topics.

The zero memory range and `REQUIRED_` values identify inputs to complete.
`patches/xnu/series` lists board patches in application order. `package/` contains
board packaging. Shared resources come from the selected SoC and component sources.

- [Device repository](https://unixnu.com/porting/device-repository)
- [Device tree](https://unixnu.com/porting/device-tree)
- [Component catalog](https://unixnu.com/reference/components)
- [Migration](https://unixnu.com/porting/migration)

`porting.toml` is the shared maintainer and agent record. Publish it with
`board.toml` and the `unixnu` topic. The central catalog workflow pins the
source and generates both language editions twice daily. Put board driver
submodules in this device repository. See the [record guide](https://unixnu.com/porting/records)
and [UFS guide](https://unixnu.com/porting/ufs).

```sh
python3 scripts/porting-record.py check --device ../UniXNU-example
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
| log only | add `qcom-usb-debug=1` to `[payload] kernel_args` |
| log + host control | also add `qcom-usb-ctl=1` (status, bounded reboot, screenshot) |
| panic end marker | `QCOM PANIC END` (only after both queues drained) |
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
firmware decision: `docs/usb-debug.md`. The image produced for the first USB run
is `boot-usbdbg.img` (`build-tag=usbdbg1`).

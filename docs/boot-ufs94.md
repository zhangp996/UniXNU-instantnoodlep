# boot-ufs94：serial=3 + delay 150s + 行 crc + quiet

ufs92 dump 行被其它 kprintf 插断。ufs94 合并三件事：安静期开始、每行
len/crc、dump 期间静默诊断；并加官方 `serial=3`。未刷机。

## 1. dump 规格

- `kona-bbdump-delay=<sec>` 默认 **150**，开始时：
  `kona bbdump: quiet=1 delay=…`、`kona bbdump: serial=0x…`、
  `kona bbdump: begin path=… size=0x… off=0x… max=0x… delay=…`；
- 每行 **256 字节**，格式：
  `kona bbdump: off=0x… len=… crc=0x… <512 hex>`；
  - crc 是 CRC32（多项式 0xedb88320）；
  - 主机可丢弃被插断/篡改的行，用 `kona-bbdump-off` 补齐；
- 每 32 KB：`kona bbdump: progress off=0x… ms=…`；
- 结束：`kona bbdump: end path=… size=0x… crc=0x…`；
- `kona-bbdump-max` 分段、`kona-bbdump-off` 续传、`kona-bbdump-usbonly=1`
  （`vc_disable_output`）保留；
- dump 期间 `kona_dump_quiet=1`，`kona bb`/`kona audit`/`kona ioconnect`
  等周期诊断提前返回；只保留 dump 行与进度。

## 2. serial=3

- `serial=` 是 **SERIALMODE 位掩码**，不是设备编号：
  - `SERIALMODE_OUTPUT=0x01`、`SERIALMODE_INPUT=0x02`
    （`osfmk/console/serial_protos.h`）；
  - 3 = OUTPUT|INPUT；
- `arm_init.c:548` 解析后打印 `Serial mode specified: %08X`；
- 实际传输是内核 serial console（首个 EFI serial/UART），USB CDC-ACM 是
  另一条 console/transport；dump 会打印 `kona bbdump: serial=0x3` 确认内核
  收到的值。

## 3. 保留

- 显示保持 ufs91 官方对照（`kona-custom=0`）、官方 archive、ADT `/vram`、
  GOP `0x9C000000`、`offline-legacy-*`、8 核、`-v`；
- `kona-completion=0`、`kona-exec-sym=0`。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs94.img`** | **`3d18a53dfff8deb20fe6ef8de5f38e4b`** | `78844b99038008f5c4564ac653ec28737f4a68b4376adf1a5e973a878daf8c07` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `c3902f9af3a8645b0001de52cedfa0a7` | `ece1f407f26b5d704c544ec7cdb14b5c3223c79905adc3a99d143c33593bfa27` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `14a2ae155f0793e882890da43df9056e` | `51b3cef43243d9e2eb3406156dc4cb02c2d63e2be8153fd38895ca3adf6df3de` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`e50a3d131135f528b42f162fcab32f361cbe05ba3b94ced85a2ce3da4ea6c3b9`；ADT sha256：
`04c04839cd71f508f4965875cef295af17a9208f35c3f99054ca70525c7d4e9e`；显示 archive sha256：`15378d283daefcb73f8cd8b01e9ccc0df1890b66f20cb355b719c71a0dc59126`；probe 源 sha256：
`9dc87c288ff4c40c0f7eb55b1d27ef7b3e5f916e84ab0222faab91d65c8c4b45`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-bbdump=1 kona-bbdump-off=0 kona-bbdump-max=0 kona-bbdump-delay=150 kona-bbdump-usbonly=1 smp=1 cpumask=0xff kona-completion=0 kona-exec-sym=0 build-tag=ufs94 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- 串口从 begin 到 end 连续、每行 crc 正确、可拼接；
- `kona bbdump: serial=0x3` 确认参数；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。

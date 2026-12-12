# boot-ufs68：S6SY791 输入诊断接入 + 端口 kotype + HID 服务匹配

已把 `input-dev` 的 S6SY791 线并入合并树，并让输入归档真正链接进内核；
payload 加 `touch=2`、`touch-hid=1`、`touch-hz=60`。同时保留端口
kobject/kotype 证据与 HID 服务匹配。未刷机。

## 1. 输入线接入（本地已验证部分）

- `drivers/In2020Input/TouchDiag.c` + `README.md`；
- `scripts/build-in2020-input.py` → `build/in2020-input/libIn2020Input.a`；
- `patches/xnu/zzz-in2020-input-diag.patch`（bsd_init weak call）；
- `board.toml` archives、`configs/instantnoodlep_defconfig`
  `CONFIG_XNU_EXTRA_LD_ARCHIVES`、`patches/xnu/series`；
- 内核 `nm` 确认 `_in2020_input_diag` 已链接。

**限制（必须明确）**：本地 `input-dev` 只到 stage 1/2（DT 资源检查 +
只读 GPIO pad），没有 I2C 传输、复位、固件加载、帧解析，也没有 HID
report。`touch-hid=1` 是官方发布开关，但本驱动没有发布路径，所以本版
**不会**创建触摸 HID 设备；stage 3/4 仍是缺口。

## 2. HID / backboardd 证据

- probe 在 gc 前打印：
  - `IOHIDSystem`、`IOHIDEventService`、`IOHIDDevice`、
    `IOHIDEventDriver` 的 present/path/class；
- backboardd trace 的 `kona bb: msg ... kotype=%#x (%s)` 现在给出
  `IOKIT_OBJECT`/`IOKIT_CONNECT`/`IOKIT_IDENT`/`BOOTSTRAP` 等 kotype 名，
  配合 `rcv/obj/mach_call` 与 verdict，可直接看出它在等哪类端口；
- `kona bb: verdict=IOSERVICE_OPEN_ATTEMPTED / MACH_WAIT_OR_MSG /
  OTHER_NO_OPEN`、`no backboardd exec seen` 保持不变；
- ufs66 的 `OPEN pid/comm`、`sel=N pid/comm`、FB OPEN 保留。

## 3. 保留

/vram、原厂槽 285/320/332、applyStateRequest surface、IOFramebuffer=0、
IOFB、isMainDisplay、registerService、user client 拦截、swap、
gc_enable(FALSE)、boot-ui-focus=backboardd、8 核 SMP、安全闸。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs68.img`** | **`b09fa11391ed2bf22e30913ac9b99cf0`** | `e6d1675aad3d70503ee93f0ccc97684741c071ca362bfda68f94fdeb9ec904ae` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `0decebfeeed21229b628b1774a53f8c3` | `1abcf55b3024734973321b8f3ecbbe3ab1f1de42d942b1fed5976fb3e8e4b7a5` | 56090624 |
| `out-ufs52y/…/payload/payload.img` | `adaad7ac84422473f4f5d6e4b691dd56` | `ec04217e6980649c26afd67848681f51bd50508943e9b3f7c68df34bcf66dbcf` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`f4082cbf8358661335e7fd24e72e4a73696d40e7b0b0b435bad3090ecab71de1`；ADT sha256：
`b5c037d75ee659adcfcbeb8fd67e7265e18398a7f042c7fc24dad88e61fca6ca`；显示 archive sha256：`1370666c446e4bfd7234eb5aa9054f48e0a0af1c2620caa2a76b699e0ddb2334`；probe 源 sha256：
`78d84c439cce162fbd87a416fe0490d731fa119a937c36f57876cabe603a8085`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 build-tag=ufs68 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- HID 服务出现：看 `IOHIDSystem`/`IOHIDEventService` 的 present 行；
- backboardd 解除：看 `OPEN pid=… comm=backboardd` 或 `kona fbclient: sel=…`
  的 comm=backboardd；
- 若仍无 HID：kotype 证据（如 `IOKIT_CONNECT`/`BOOTSTRAP`）给出它等待的
  端口类别；本版没有触摸 HID 发布路径，不能宣称已解除阻塞；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。

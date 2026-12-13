# boot-ufs145：VerifiedRoot owner root 授权 + 正式 10 项（无安全开关、无 ignition 跳过）

> `hardware_tested = true` — 已刷 ufs145 实机（2026-12-13，镜像 md5
> `7ad90c97bcf10237dbb6f90659204dfe`）：**panic=0**，OS 窗口 owner 授权成功
> （`accepted=1`），但 **SystemOS 窗口未授权**，`boottask=0`。本布尔只表示该镜像
> 已上机；本轮仅 OS 窗口通过、SystemOS 未通过，修复由 ufs146 完成
> （见 `docs/boot-ufs146.md`）。实机结果见 §5.5。
> 目标：让 `!error && cache_authorized && root_recheck` 成立，由
> `offline-owner-systemos-mount.patch` 置 dyld flags **bit 3（no ignition）**，
> 从而正式参数集不再需要 `amfi_get_out_of_my_way` / `kona-allow-unverified` /
> `kona-cs-attach-nocheck` / `cs_debug` / `kona-skip-ignition`。

## 1. 相对 ufs144 的改动

| 项 | ufs144 | ufs145 |
| --- | --- | --- |
| owner policy | 无（`UfsVrStub.c` 的 `vr_open`/`vr_verify_block`/`vr_xnu_crypto` 全部 no-op） | 本地 owner key 签名的 OS/SystemOS 策略；`libVerifiedRootProbe.a`（65,296,552 B）经 `XNU_EXTRA_LD_ARCHIVES` 链接 |
| UFS 窗口授权 | `configureVerification()` 第一行 `return true`（未验证放行） | 按 `image_bytes == bytes` 选唯一策略，`vr_open` + 逐块 `vr_verify_block` |
| root/cache API | `zzz-owner-bringup-stubs.patch` 仅 `kona-allow-unverified=1` 返回 1 | 新 `native_ufs_device_authorized()`：唯一 IOMedia + 媒体 UUID + provider 链上的 `NativeUfsBlock::authenticatesVolume` |
| boot manifest | `native_verified_block_manifest_sha384` 桩 `return 0`；根 UUID 写成 sheng 的 `04769D26-…` | 新补丁改为真实策略包络 SHA-384，根 UUID `97A3EB1A-…` |
| dyld bit3 证据 | 无 | 置位/未置位都打印一行 `kona owner: dyld_flags=…` |
| 参数集 | 正式 10 + overlay 6（含 4 个安全开关 + `kona-skip-ignition` + `serial=3`） | **正式 10 项，无 overlay** |

新增/修改文件（设备仓库）：
- `scripts/build-ufs145-root-policies.py` — 官方 `manifest.py`/`verify_image.py` 生成策略；
- `scripts/build-ufs145-verified-root.py` — 生成 `libVerifiedRootProbe.a`；
- `drivers/KonaUfs/NativeUfs.cpp` — 真实验签消费 + `native_ufs_device_authorized`/`native_ufs_manifest_sha384`；
- `drivers/KonaUfs/UfsVrStub.c` — 只保留 boot-progress 弱符号；
- `patches/xnu/zzz-ufs145-owner-auth.patch` — 去掉 `kona-allow-unverified` 旁路；
- `patches/xnu/zzz-ufs145-boot-manifest.patch` — 真实 manifest 哈希 + 本机根 UUID；
- `patches/xnu/zzz-ufs145-dyld-log.patch` — dyld bit3 串口日志；
- `configs/instantnoodlep_defconfig` — 追加 `libVerifiedRootProbe.a` 到 `CONFIG_XNU_EXTRA_LD_ARCHIVES`；
- `board.toml` — `[os_overrides."ios-16.5-20F66".kernel].archives` 增加 `build-ufs145-verified-root.py`。

## 2. owner policy（expected / observed）

owner key：本地测试锚点 `build/verified-root-host/keys/owner.pem`（3072-bit RSA，
不入库）。两窗口共用同一 anchor。

| 窗口 | 镜像字节 | 块数 | 镜像 sha256 | 签名 UUID | manifest sha256 |
| --- | --- | --- | --- | --- | --- |
| OS | 5,628,790,272 | 1,374,217 | `4a44bc09…af813bd` | `97A3EB1A-5218-4936-BC85-9574EC2C8CC9` | `018b7607c6c586f7…` |
| SystemOS | 2,726,297,600 | 665,600 | `2279bf44…8aafdd3` | `556915A0-5005-4DE5-B3E4-6B489DBB4C1A` | `89b22f1f0099e190…` |

- `verify_image.py`：`real_c_signature_and_block_verification = true`，
  `blocks_verified` 与上表一致，`trusted_key_sha256 = ef0b69814f839c4c…`（两窗口相同）。
- 窗口 sha256 与 `userdata-root.json` 的窗口记录逐字节一致（镜像即已刷
  userdata 的窗口字节，不是重建副本）。
- 窗口超级块复核：OS 窗口 GPT UniqueGUID 与 APFS 卷 UUID 均为 `97A3EB1A-…`
  （`SydneyF20F66.D22D221OS`）；SystemOS 窗口是裸 APFS 容器（`NXSB`，665,600 块），
  APFS 卷 UUID 为 `556915A0-…`（`SydneyF20F66.D22D221SystemCryptex`），与策略一致。
- Data seed（1,032,320 B，sha256 `58456fb4…`，UUID `EBCC2299-…`）与
  `payload.json`/`runtime/inputs.json` 一致；它走 `native_ram_block_volume_seed`，
  不参与 root 授权。

## 3. 内核中的授权证据（离线）

| 检查 | 结果 |
| --- | --- |
| 策略归档 | `build/ufs145-verified-root/libVerifiedRootProbe.a`，65,296,552 B |
| 策略魔数 | `kernel.macho` 中 `VROOT01` 出现 **2** 次（OS / SystemOS） |
| owner 符号 | `_verified_root_policies`、`_verified_root_policy_count`、`_verified_root_key`、`_verified_root_manifest`、`_verified_root_systemos_manifest` 均定义 |
| crypto | `_vr_open`、`_vr_verify_block`、`_vr_xnu_crypto`（source corecrypto 适配） |
| 真实授权 | `_native_ufs_device_authorized`、`_native_ufs_manifest_sha384`、`_native_ufs_block_authenticates` |
| 状态点 | `_native_owner_cache_authorized`、`_native_owner_cache_root_recheck`、`_native_owner_cache_dyld_flags` |
| dyld 日志 | 内核含字符串 `kona owner: dyld_flags=%#llx bit3=1 cache_authorized=1 root_recheck=1 (no ignition)` |
| 参数守卫 | `payload.json` 的 `kernel_args` 恰为正式 10 项；构建脚本断言无 `kona-allow-unverified` / `kona-cs-attach-nocheck` / `cs_debug` / `kona-skip-ignition` / `amfi_get_out_of_my_way` / `serial=3` |

## 4. 参数表（payload.json，正式 10 项）

`-v debug=0x14e boot-progress=1 -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 smp=1 armcpu-spi-ipi=1`

## 5. 产物与四个 md5

| 产物 | 大小 | md5 | sha256 |
| --- | --- | --- | --- |
| `out-ufs52y/…/kernel/kernel.macho` | 121,942,016 B | `8334ac8ee992328c43a29a71ecbc1739` | `86039640612cda98dc62b7d154858752c2696531b47f1af40c8419cc18d29db6` |
| `out-ufs52y/…/payload/payload.img` | 134,217,728 B | `712400ecedd8da8e1ed6b1d0393871e1` | `36088260cc728ed7840d43ff93f16a558d7ce8453ebf2e30d7334f3264e9d884` |
| `/opt/in2020/boot/boot-ufs145.img` | 139,321,344 B | `7ad90c97bcf10237dbb6f90659204dfe` | `86e9ee0072a416c13bd49724c6800b5d668ffa93b3d910c8982ffc1d9b4bbcba` |
| UEFI FD（固定输入） | 4,194,304 B | `90043951faa74391714b7d4a69bb3c3f` | — |

`payload.json`：`kernel_sha256 = 86039640…`，`payload_kernel_sha256 = 551424ea…`，
`payload_sha256 = 36088260…`。干净树：构建完成后 `git -C /opt/in2020/ufs52b-dev
status --porcelain` 为空（本轮改动逐项提交；`.build-ufs145-*.log` 由 `.gitignore` 覆盖）。

## 5.5 实机结果（ufs145，2026-12-13）

镜像 `/opt/in2020/boot/boot-ufs145.img`（md5 `7ad90c97bcf10237dbb6f90659204dfe`）。
结果：**panic=0**，但 **`boottask=0`**，链路只走到 OS 窗口。

| 判据 | 实机结果 | 结论 |
| --- | --- | --- |
| OS 窗口 owner 授权 | `NativeUfs: owner auth dev=0x1000009 media=SydneyF20F66.D22D221OS uuid=97A3EB1A-... window=OS policy=1 accepted=1` | **通过**：owner 签名策略链对 OS 窗口是通的 |
| SystemOS 窗口 owner 授权 | `kona owner auth: no authenticated media slice for uuid=556915a0-5005-4de5-b3e4-6b489dbb4c1a yet`，重试到 20000 ms 仍失败 | **未通过** |
| carrier | `kona carrier: ... rootauth=0 accept=0 dir=/System/Cryptexes/OS/...` | **未通过**（依赖 SystemOS 授权） |
| panic | 0 | 通过 |
| boot task | 0 | **未通过** |
| dyld bit3 | 未出现置位日志（`cache_authorized=0`） | **未通过** |

**判定**：OS 窗口说明 owner 策略、`vr_open`、`native_ufs_device_authorized`
与 signed-volume 匹配整体可用；失败集中在 SystemOS 窗口的**媒体身份**：
`native_ufs_device_authorized()` 要求 IOMedia 的 `UUID` 属性等于
`556915a0-…`，而 SystemOS 窗口是**没有 GPT 的裸 APFS 容器**（NXSB，
665,600 块），其卷媒体可能根本不发布 `UUID` 属性；OS 窗口的 UUID 来自
userdata 生成时 pinned 的 GPT UniqueGUID（`97A3EB1A-…`），所以只有 OS 命中。
ufs146 因此加入 IOMedia/窗口清单打印，并在“媒体没有 UUID 属性”时用**已验证
窗口的签名策略 UUID**做绑定（媒体确实发布 UUID 且与请求不一致时仍拒绝）。

**ufs146 已解决并实机通过**：SystemOS 窗口实机
`media_uuid=556915A0-…` 与 `policy_uuid` 一致、`verified=1`；
`dyld_flags=0x8 bit3=1 cache_authorized=1 root_recheck=1`，`boottask=73`，
`panic=0`。详见 `docs/boot-ufs146.md`。

## 6. 上机判据

刷入 `/opt/in2020/boot/boot-ufs145.img` 后，串口（`console=ttyMSM0`，115200）
应满足：

1. **owner 策略加载**：
   - `NativeUfs: prepared window=… size=5628790272 …`（OS）与
     `size=2726297600 …`（SystemOS）；
   - `NativeUfs: window '…' signed uuid 97A3EB1A-…` / `556915A0-…`；
   - **没有** `policy count invalid` / `no capacity-matching policy` /
     `owner signature and hash table` 失败。
2. **媒体/策略绑定**：
   - `NativeUfs: owner auth dev=… media=… uuid=97A3EB1A-… window=… policy=1 accepted=1`；
   - `NativeUfs: owner auth dev=… uuid=556915A0-… … accepted=1`。
3. **cache_authorized=1、root_recheck=1**：
   - `kona owner auth: selected /dev/diskN sM dev=… uuid=556915A0-… (authenticated …)`；
   - 串口**没有** `offline owner SystemOS mount failed`；
   - 若能在 panic 页/调试器读 checkpoint：
     `_native_owner_cache_authorized == 1` 且 `_native_owner_cache_root_recheck == 1`。
4. **dyld flags bit3 置位**：
   - `kona owner: dyld_flags=0x…9 bit3=1 cache_authorized=1 root_recheck=1 (no ignition)`
     （低 3 位至少 bit3 为 1）；
   - 不出现 `kona owner: dyld flags bit3 NOT set error=…`。
5. **ignition sysctl 不被调用或立即返回**：
   - 不再出现 ufs143 的 watchdog `sysctl_mib=103.101.116.100`
     （`security.mac.img4.ignition_blob`）；
   - 若出现 `kona ignition: skip sysctl …`，说明仍有人查 ignition，判为**未通过**
     （ufs145 没有传 `kona-skip-ignition`）。
6. **boot manifest**：
   - `kona manifest: publish refused status=…` **不出现**（出现表示 `/chosen` 已有
     Apple/firmware manifest 或哈希不匹配；此时 bit3 仍会置位，但 manifest 未发布）。
7. **panic=0**，**boot task ≠ 0**（目标 ≥ ufs144 的 44，最好继续推进）。
8. **8 核**：`kona cpu: cpus=8 avail=8 run=7`。
9. 用户态：launchd/backboardd 进入用户态，无 rootauth/AMFI panic。

## 7. 失败时的记录项

- 最后一条 watchdog 行（`sysctl_mib`、`boottask`）；
- 所有 `NativeUfs:` / `kona owner` / `kona carrier` 行；
- 完整 `payload.json` 参数表；
- panic 时的 checkpoint：`_native_owner_cache_authorized`、
  `_native_owner_cache_root_recheck`、`_native_owner_cache_stage`、
  `_native_owner_cache_mount_status`、`_native_owner_cache_dyld_flags`。

## 8. 风险与待办

- **未上机**：以上均为构建期证据，授权链是否真正成立只能由 IN2020 实测判定。
- 若 3/4 未通过，按 §7 记录 checkpoint；常见原因：
  - SystemOS APFS volume slice 的 IOMedia UUID 不是 `556915a0…`（则
    `kona owner auth` 不会 accepted）；
  - 设备上的 userdata 窗口与 `userdata.img` 不一致（则 `vr_open` 失败）；
  - source corecrypto 在窗口 prepare 时尚未初始化（`policy selection` 后失败）。
- 去掉 `kona-cs-attach-nocheck` 后 `ubc_cs_blob_add` 是否接受 dyld cache blob，
  是另一项独立的实机判据（不在本构建可证范围）。
- `kona-skip-ignition` 解析仍留在 `zzz-ufs48`（登记在 `porting.toml [diagnostics]`），
  但 ufs145 不再传它；实测通过后可按登记删除代码。

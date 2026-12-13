# boot-ufs146：SystemOS 窗口授权诊断 + 无媒体 UUID 的签名策略绑定

> `hardware_tested = true` — 已在 IN2020 实机验证（2026-12-13，镜像 md5
> `361a0b66db7e2063d4aa530b561d148c`）：**panic=0、boot task=73**（到
> `launchd_cache_loader`），OS 窗口 `verified=1 binding=media_uuid`，SystemOS 窗口
> `media_uuid=556915A0-…` 与 `policy_uuid` 一致且 `verified=1`，
> `dyld_flags=0x8 bit3=1 cache_authorized=1 root_recheck=1 (no ignition)`，
> carrier 命中 `/System/Library/Caches/com.apple.dyld`，backboardd(pid=55) 已 exec。
> 正式 10 项参数不变，**无 4 个安全开关、无 `kona-skip-ignition`**。实机明细见 §5.5。
>
> 结论：官方 VerifiedRoot / owner-root 授权链已打通；四个安全开关与
> `kona-skip-ignition` 的**删除条件达成**。8 核证据已补：`kona cpu: cpus=8
> boot=3 avail=8 run=7`、`step=0,7,7,7,7,7,7,7 fail=0`。剩余确认项：SpringBoard
> 存活/退出窗口（按 `kona alive` / `kona exit` 行）。

## 1. 根因判断

OS 窗口成功行（ufs145）：

```
NativeUfs: owner auth dev=0x1000009 media=SydneyF20F66.D22D221OS \
uuid=97A3EB1A-5218-4936-BC85-9574EC2C8CC9 window=OS policy=1 accepted=1
```

SystemOS 失败行（ufs145）：`kona owner auth: no authenticated media slice for
uuid=556915a0-… yet`。

`native_ufs_device_authorized()` 原先要求 IOMedia 的 `UUID` 属性
**等于** 请求的 `556915a0-…`。但两个窗口的媒体身份来源不同：

| 窗口 | 内容 | 媒体 UUID 来源 |
| --- | --- | --- |
| OS | GPT 磁盘镜像（APFS 分区） | userdata 生成时把 GPT APFS 分区 UniqueGUID **pin** 成 APFS 卷 UUID `97A3EB1A-…`，`NativeUfs`/IOGUIDPartitionScheme 发布该 UUID → 命中 |
| SystemOS | **裸 APFS 容器**（`NXSB`，665,600 块，无 GPT） | 没有 GPT 可 pin；APFS 卷媒体可能**不发布 `UUID` 属性** → 永远不命中 |

策略本身是对的：SystemOS 窗口超级块的 APFS 卷 UUID 就是
`556915A0-5005-4DE5-B3E4-6B489DBB4C1A`，`image_bytes` 2,726,297,600 /
665,600 块也与 policy 一致。问题在“媒体身份”这一跳，不在签名或块数。

## 2. ufs146 改动

1. **完整清单**：新增 `native_ufs_print_media_inventory()`，在
   `native_owner_cache_prepare()` 入口（`kona_systemos_mount` 之后）调用一次，
   打印：
   - 每个已准备窗口：`label / offset / bytes / policy_uuid / verified`；
   - 每个已发布 IOMedia：`dev / name / uuid（或 -）/ bytes / 所属 NativeUfs 窗口`。
2. **每窗口策略匹配日志**：`configureVerification()` 对每个窗口打印
   `offset/bytes/policy_bytes/policy_uuid/vr_open/matched`；无匹配策略时也打印。
3. **绑定修正**：`native_ufs_device_authorized()` 改为
   - 媒体**有** `UUID` 属性：仍必须与请求/签名策略 UUID 完全一致（大小写不敏感）；
   - 媒体**没有** `UUID` 属性：绑定到 provider 链上**已验证的 `NativeUfsBlock` 的签名策略 UUID**，
     且请求的 cache UUID 必须等于该策略 UUID（`binding=policy-only(no media uuid)`）。
   - 媒体有 UUID 但与请求不一致：仍拒绝并打印实际值
     （`binding=media-uuid-mismatch`），便于下一轮按实际值重签 policy。
4. UUID 比较改为大小写不敏感（`556915a0` vs `556915A0`）。
5. 新 patch：`patches/xnu/zzz-ufs146-media-inventory.patch`（内核启动路径调用清单）。

## 3. 构建期证据

| 检查 | 结果 |
| --- | --- |
| 清单符号 | `_native_ufs_print_media_inventory` @ `fffffff00b833bbc` |
| 授权符号 | `_native_ufs_device_authorized`、`_native_ufs_manifest_sha384` |
| 策略符号 | `_verified_root_policies`、`_vr_open` |
| 诊断字符串 | `NativeUfs: media inventory begin/end`、`NativeUfs: window[%u] label=… policy_uuid=…`、`NativeUfs: media dev=… uuid=… window=…` 均在 `kernel.macho` |
| 参数守卫 | `payload.json` 恰为正式 10 项，无安全/ignition 开关 |

## 4. 产物与四个 md5

| 产物 | 大小 | md5 | sha256 |
| --- | --- | --- | --- |
| `out-ufs52y/…/kernel/kernel.macho` | 121,942,016 B | `1c468a47a1957e7b558af0c726f7caa8` | `9e1994bf5b4bf8cc385775f1f13b4402ed17c270df1955ccfa2286415699ec75` |
| `out-ufs52y/…/payload/payload.img` | 134,217,728 B | `05e1cf556cf6aab370a51130a46e1e30` | `94bac158a6ec2a11e52dc83095acb9335c7e163d37af28a4f7963e1949187334` |
| `/opt/in2020/boot/boot-ufs146.img` | 139,321,344 B | `361a0b66db7e2063d4aa530b561d148c` | `c5e20bf95ccff1f839235ebe3300abb243ce0c8a5bd42090bc611f0fac05b538` |
| UEFI FD（固定输入） | 4,194,304 B | `90043951faa74391714b7d4a69bb3c3f` | — |

`payload.json`：`kernel_sha256 = 9e1994bf…`，参数 =
`-v debug=0x14e boot-progress=1 -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 smp=1 armcpu-spi-ipi=1`。

## 5. 上机判据与日志对照

刷入后串口应出现（顺序大致为：清单 → SystemOS 授权 → mount → manifest → dyld）：

1. **清单（两个窗口都要）**：
   ```
   NativeUfs: media inventory begin (owner cache prepare)
   NativeUfs: window[0] label=OS offset=1048576 bytes=5628790272 policy_uuid=97A3EB1A-… verified=1
   NativeUfs: window[1] label=SystemOS offset=5630853120 bytes=2726297600 policy_uuid=556915A0-… verified=1
   NativeUfs: media dev=0x… name=SydneyF20F66.D22D221OS uuid=97A3EB1A-… bytes=… window=OS
   NativeUfs: media dev=0x… name=… uuid=- bytes=… window=SystemOS
   NativeUfs: media inventory end
   ```
2. **SystemOS 窗口 accepted=1**：以下三选一（按实际媒体身份）：
   - `binding=media+policy`（媒体 UUID = 556915A0，最强）；
   - `binding=policy-only(no media uuid)`（媒体无 UUID，按已验证窗口策略绑定）；
   - `binding=policy-uuid-mismatch` / `media-uuid-mismatch` → **失败**，记录打印出的
     `media_uuid=` / `policy_uuid=`，下一轮按实际值重签 policy 或对齐配置。
3. **carrier**：`kona carrier: … rootauth=1 accept=1`。
4. **dyld bit3**：`kona owner: dyld_flags=0x…9 bit3=1 cache_authorized=1 root_recheck=1 (no ignition)`。
5. **ignition 不阻塞**：不再出现 watchdog `sysctl_mib=103.101.116.100`；
   若出现 `kona ignition: skip sysctl` 也算未通过（本镜像不传该开关）。
6. **boot manifest**：不出现 `kona manifest: publish refused status=…`。
7. **panic=0**、**boot task 出现并推进**（> ufs145 的 0）。
8. **8 核**：`kona cpu: cpus=8 avail=8 run=7`。

## 5.5 实机结果（ufs146，2026-12-13）

镜像 `/opt/in2020/boot/boot-ufs146.img`（md5 `361a0b66db7e2063d4aa530b561d148c`），
正式 10 项参数，无 4 个安全开关、无 `kona-skip-ignition`。

| 判据 | 实机结果 | 结论 |
| --- | --- | --- |
| panic | **0** | 通过 |
| boot task | **73**（到 `launchd_cache_loader`） | 通过 |
| OS 窗口 owner | `verified=1 binding=media_uuid`（`uuid=97A3EB1A-…`） | 通过 |
| SystemOS 窗口 owner | `media_uuid=556915A0-5005-4DE5-B3E4-6B489DBB4C1A` 与 `policy_uuid` 一致、`verified=1` | 通过（媒体 UUID 实际存在，`media+policy` 命中） |
| dyld bit3 | `kona owner: dyld_flags=0x8 bit3=1 cache_authorized=1 root_recheck=1 (no ignition)` | 通过 |
| carrier | `kona carrier: directory match /System/Library/Caches/com.apple.dyld` | 通过 |
| 用户态 | backboardd(pid=55) exec | 通过 |
| 参数集 | 正式 10 项；无 `amfi_get_out_of_my_way` / `kona-allow-unverified` / `kona-cs-attach-nocheck` / `cs_debug` / `kona-skip-ignition` | 通过 |
| 8 核 | `kona cpu: cpus=8 boot=3 avail=8 run=7`、`step=0,7,7,7,7,7,7,7 fail=0` | 通过 |
| SpringBoard/backboardd | backboardd(pid=55) exec；SpringBoard 退出/存活未在摘录的 `kona alive`/`kona exit` 行中判定 | backboardd 通过；SpringBoard 待 ufs147 抓取 |

8 核证据（实机日志逐字）：

```
kona cpu: cpus=8 boot=3 avail=8 run=7
step=0,7,7,7,7,7,7,7 fail=0
```

SpringBoard/backboardd：`backboardd(pid=55)` 已 exec 是既有证据。本次 ufs146
摘录没有给出 `kona alive: t=…` 或 `kona exit: comm=SpringBoard …` 行，因此不宣称
SpringBoard 在某个窗口内存活或退出；ufs147 上机时按这两类行记录：

- `kona alive: t=… pid1_state=… …` 持续出现 → 窗口仍在；
- `kona exit: comm=SpringBoard pid=… status=… last_syscall=…` → SpringBoard 在
  该时刻退出（记录时间与 status）。

**判定**：官方 VerifiedRoot / owner-root 授权链打通。SystemOS 裸 APFS 窗口的卷媒体
在实机上确实发布了 `media_uuid=556915A0-…`，与签名策略一致（`binding=media+policy`）。
四个安全开关与 `kona-skip-ignition` 的删除条件达成；正式 10 项集可以冻结。冻结前
只需补记 8 核行与 SpringBoard/backboardd 的后续存活（这属于观测记录，不改镜像）。

## 6. 若仍失败

按清单的 `media_uuid=` 与 `policy_uuid=` 二选一处理：

- 媒体 UUID 是另一个值 `X`：用 `scripts/build-ufs145-root-policies.py` 的
  `WINDOWS['SystemOS'] = X`（或新增 `--uuid` 参数）重签 SystemOS policy，
  重新生成 `libVerifiedRootProbe.a`；同时把 `CONFIG_XNU_OWNER_CACHE_VOLUME_UUID`
  对齐为 `X`。
- 媒体没有 UUID 且 `binding=window-unverified`：说明 SystemOS 窗口的
  `configureVerification` 没通过，按 `NativeUfs: window 'SystemOS' … vr_open=/matched=`
  行定位（块数/镜像/签名）。
- `accepted=1` 但 `cache_authorized=0`：看 `native_owner_cache_mount_status`、
  `native_union`、`actual == selected` 与 mount 日志。

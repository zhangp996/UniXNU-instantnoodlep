# ufs145：VerifiedRoot / owner root 授权差距表与最小实现

> 目标链路（官方）：`manifest.py` 用本地 3072-bit RSA owner key 对原版 OS/SystemOS
> 窗口的 4096 B 顺序块哈希签名 → 策略随内核链接 → `NativeUfs` verified-block 驱动按
> 策略选择并校验每次读取 → `native_verified_block_root_authorized()` 用媒体 UUID
> 匹配签名策略 → `!error && cache_authorized && root_recheck` 成立 →
> `offline-owner-systemos-mount.patch` 置 dyld flags bit 3（no ignition）。
>
> 本文记录 **构建前盘点、缺口、已实现内容**；上机判据见 `docs/boot-ufs145.md`。
> 本轮全部为本地构建，未刷机。

## 1. 官方输入（已读）

| 官方文件 | 关键内容 |
| --- | --- |
| `docs/zh/concepts/security.md` | verified root：`kits/VerifiedRoot` 提供签名策略包；策略按容量用 `--verified-root-bundle` 选择；`XNU_VERIFIED_ROOT_PROBE`/`XNU_OWNER_ROOT_*` 是根策略输入 |
| `kits/VerifiedRoot/tools/manifest.py` | `VROOT01` 头 160 B + RSA3072 签名 384 B + 每 4096 B 一块的 SHA-256 表；记录 `volume_uuid`、`generation`、`image_sha256` |
| `kits/VerifiedRoot/tools/verify_image.py` | 用编译后的 C provider 重开签名并逐块校验整幅镜像 |
| `kits/VerifiedRoot/src/verified_root.c` | `vr_open` 校验头/密钥/签名/哈希表；`vr_verify_block` 校验单块 |
| `patches/xnu/offline-owner-*.patch` | root binding audit、crypto probe、boot manifest、cache carrier、SystemOS mount、z-air |
| `scripts/build-xnu-4k-baseline.sh` | `XNU_OWNER_ROOT_TRUST` 要求 `XNU_OWNER_ROOT_AUDIT=1` 且（`XNU_NATIVE_VIRTIO_BLOCK=1` 或 `XNU_SOURCE_STORAGE=1`）；`OWNER_ROOT_PROBE=1` 时链接 `build/verified-root-xnu/libVerifiedRootProbe.a` |
| `scripts/build-verified-root-probe.py` | 把 policy 编成 `_verified_root_manifest`/`_verified_root_systemos_manifest`/`_verified_root_policies`/`_verified_root_key` |
| `scripts/check-owner-*.py`、`check-image4-service-checkpoints.py`、`audit-image4-ignition.py` | owner binding/crypto/manifest 与 ignition 的 checkpoint 字段 |

说明：`XNU_VERIFIED_ROOT_PROBE=1` 强制 `XNU_CRYPTO_BOOTSTRAP=prelinked`；本板正式
配置是官方 source corecrypto（`CONFIG_XNU_SOURCE_CORECRYPTO14=y`），与 sheng
source-storage 配置一致。因此 ufs145 用同样的 VerifiedRoot 产物
（`verified_root.c` + `xnu_crypto.c` + 签名策略 + owner anchor）经
`XNU_EXTRA_LD_ARCHIVES` force-load，而不启用 probe 的 prelinked 分支。

## 2. 构建前盘点

| 项目 | 构建前状态 | 证据 | ufs145 处理 |
| --- | --- | --- | --- |
| `CONFIG_XNU_OWNER_ROOT_TRUST` / `AUDIT` | 1 / 1 | `configs/instantnoodlep_defconfig:51,61` | 保持 |
| `CONFIG_XNU_OWNER_CACHE_MOUNT` / `CACHE_STARTUP` | 1 / 1 | 同上 `:52,53` | 保持 |
| `CONFIG_XNU_OWNER_UNION_SYSTEMOS` | 1 | 同上 `:54` | 保持 |
| `CONFIG_XNU_OWNER_CACHE_CARRIER` | 1 | 同上 `:56` | 保持 |
| `CONFIG_XNU_OWNER_BOOT_MANIFEST` | 1 | 同上 `:70` | 保持 |
| `CONFIG_XNU_OWNER_CACHE_VOLUME_UUID` | `556915a0-…` | 同上 `:55` | 保持（SystemOS 策略 UUID 与之一致） |
| `CONFIG_XNU_OWNER_ROOT_VOLUME_UUID` | **无**（publish 用 sheng 的 `04769D26-…` 字面量） | `kern_exec.c:6938` | 新补丁改为 `97A3EB1A-…` |
| `CONFIG_XNU_VERIFIED_ROOT_PROBE` | **无** | defconfig 无此键 | 按 source-crypto 路线不启用，改用 EXTRA_LD_ARCHIVES |
| `VerifiedRoot` 组件 | 已在 `board.toml [components].include` | `board.toml` | 保持 |
| owner key / policy bundle | **无** | 无 `build/verified-root-*`、无 key | **已生成**（见 §3） |
| `UfsVrStub.c` | `vr_open`/`vr_verify_block`/`vr_xnu_crypto` 全部 no-op（`return 0`） | `drivers/KonaUfs/UfsVrStub.c`（构建前） | 只剩 boot-progress 弱符号 |
| `NativeUfsBlock::configureVerification()` | 第一行无条件 `return true;`（“admitting it unverified”） | `NativeUfs.cpp:2315-2327`（构建前） | 删除该旁路，走真实策略选择 |
| owner root/cache API | `zzz-owner-bringup-stubs.patch`：仅 `kona-allow-unverified=1` 返回 1；`_volume_device` 同门控 | `patches/xnu/zzz-owner-bringup-stubs.patch` | 新补丁改为真实媒体/策略校验 |
| boot manifest hash | `zzz-ufs51` 里 `native_verified_block_manifest_sha384` 桩 `return 0` | `patches/xnu/zzz-ufs51-data-mount.patch` | 新补丁委托 `native_ufs_manifest_sha384` |
| OS/SystemOS 窗口镜像 | **有**：`/opt/in2020/boot/userdata.img` + `userdata-root.json` | OS 5,628,790,272 B / sha256 `4a44bc09…`；SystemOS 2,726,297,600 B / `2279bf44…` | 直接以窗口字节签名 |
| Data seed | **有**：`/opt/in2020/payload/data.dbr`，1,032,320 B | sha256 `58456fb4…`，UUID `EBCC2299-B76F-4E2A-ADE4-0A4D30D5180F` | 与 `payload.json`/`runtime/inputs.json` 一致；不参与 root 授权（`native_ram_block_volume_seed`） |
| `/chosen/system-volume-auth-blob` | **有**：`root_hash/system-volume-auth-blob.bin`，208 B | sha256 `a4f3a964…` | 与 board.toml 记录一致 |
| 正式参数集 | `board.toml [payload] kernel_args` 已是 10 项、无安全开关 | `board.toml` | ufs145 直接用正式集（不再加 overlay） |
| ufs143/144 overlay | 5 个 overlay 参数：`kona-allow-unverified`、`kona-cs-attach-nocheck`、`cs_debug`、`kona-publish-reverse`、`kona-skip-ignition` | `configs/ufs143-sec.toml`/`ufs144-sec.toml` | ufs145 **不加 overlay** |

## 3. 已生成的 owner policy（expected / observed）

镜像输入：窗口字节直接取自已刷入的 `/opt/in2020/boot/userdata.img`
（`userdata-root.json` 的 offset/size/sha256），其 IPSW 来源为：

| IPSW 成员 | 本地路径 | sha256 |
| --- | --- | --- |
| OS | `/opt/UniXNU/out/ipsw/20F66/096-04088-077.dmg` | `64354ba3475d3c34d6fc531f75585a7b24af0fdb7a3a8a2bdf95c7f351a3f290` |
| Cryptex1,SystemOS | `/opt/UniXNU/out/ipsw/20F66/096-04666-078.dmg` | `2279bf443856fcb6a3f00b1fa06a32ba02a66fdf6ab6b12019462c7498aafdd3` |

所有者密钥（本地测试锚点，不入库）：`build/verified-root-host/keys/owner.pem`
（3072-bit RSA，modulus sha256 前 16 位 `160486d7a01d0cd1`）。

| 窗口 | 镜像字节 | 块数 | 镜像 sha256 | 签名 volume UUID | manifest sha256 |
| --- | --- | --- | --- | --- | --- |
| OS | 5,628,790,272 | 1,374,217 | `4a44bc094c04d2fdae9e48b536d58a7891585a04b1ce84dcfbbd56994af813bd` | `97A3EB1A-5218-4936-BC85-9574EC2C8CC9` | `018b7607c6c586f7…` |
| SystemOS | 2,726,297,600 | 665,600 | `2279bf443856fcb6a3f00b1fa06a32ba02a66fdf6ab6b12019462c7498aafdd3` | `556915A0-5005-4DE5-B3E4-6B489DBB4C1A` | `89b22f1f0099e190…` |

- 两窗口镜像 sha256 与 `userdata-root.json` 中记录的窗口 sha256 **逐字节一致**。
- 直接用窗口超级块复核身份：OS 窗口的 GPT APFS 分区 UniqueGUID 与 APFS 卷 UUID
  都是 `97A3EB1A-…`（`SydneyF20F66.D22D221OS`，role SYSTEM）；SystemOS 窗口是裸
  APFS 容器（`NXSB`，665,600 块），APFS 卷 UUID 是 `556915A0-…`
  （`SydneyF20F66.D22D221SystemCryptex`）。两者都与签名策略的 volume UUID 相同。
- `verify_image.py` 报告：`real_c_signature_and_block_verification=true`，
  `blocks_verified` 与上表一致，`trusted_key_sha256` 两窗口相同
  （`ef0b69814f839c4c…`）。
- 生成脚本：`scripts/build-ufs145-root-policies.py`（设备仓库；只读镜像流 +
  官方 `manifest.py` / `verify_image.py`，不做任何签名伪造）。

## 4. 最小实现改动

1. **策略消费归档**：`scripts/build-ufs145-verified-root.py` 生成
   `build/ufs145-verified-root/libVerifiedRootProbe.a`（65,296,552 B），内含
   `_verified_root_manifest`、`_verified_root_systemos_manifest`、
   `_verified_root_policies`（2 项）、`_verified_root_policy_count`、
   `_verified_root_key`、`vr_open`/`vr_verify_block`/`vr_xnu_crypto`。
   `CONFIG_XNU_EXTRA_LD_ARCHIVES` 追加该归档。
2. **UFS 消费策略**：删除 `configureVerification()` 的无条件放行；窗口按
   `image_bytes == bytes` 选择唯一策略，`vr_open` 通过后逐块校验。
3. **真实授权 API**：`NativeUfs.cpp` 新增 `native_ufs_device_authorized(dev, uuid, digest)`，
   按 dev 找唯一 IOMedia、匹配媒体 UUID、在 provider 链上找到 `NativeUfsBlock`
   并调用 `authenticatesVolume`；`native_ufs_manifest_sha384` 复用它。
   `zzz-ufs145-owner-auth.patch` 把 `native_verified_block_root_authorized` /
   `native_verified_block_volume_device` 从 `kona-allow-unverified` 旁路改成上述真实校验。
4. **boot manifest**：`zzz-ufs145-boot-manifest.patch` 把发布用的根 UUID 从 sheng 的
   `04769D26-…` 改成本机 `97A3EB1A-…`，并把 `native_verified_block_manifest_sha384`
   从 `return 0` 桩改为对已认证策略包络的 SHA-384。
5. **去旁路**：`UfsVrStub.c` 不再定义 no-op `vr_*`（只保留 boot-progress 弱符号），
   正式构建不再传 4 个安全开关与 `kona-skip-ignition`。

## 4.5 ufs145 实机结果与缺口定位（2026-12-13）

ufs145 镜像（md5 `7ad90c97…`）实测 **panic=0、boottask=0**：

- **OS 成功**：
  `NativeUfs: owner auth dev=0x1000009 media=SydneyF20F66.D22D221OS uuid=97A3EB1A-… window=OS policy=1 accepted=1`。
  说明 owner 策略、`vr_open`、provider 链和 signed-volume 匹配整体可用。
- **SystemOS 失败**：
  `kona owner auth: no authenticated media slice for uuid=556915a0-… yet`，
  重试到 20000 ms；`kona carrier: … rootauth=0 accept=0`。
- **定位**：SystemOS 窗口是没有 GPT 的裸 APFS 容器（NXSB，665,600 块），
  其卷媒体很可能**不发布 `UUID` 属性**；OS 窗口的 UUID 来自 userdata 生成时
  pinned 的 GPT UniqueGUID，所以只有 OS 命中。ufs146 增加 IOMedia/窗口清单，
  并在媒体无 UUID 时改为绑定到“已验证窗口的签名策略 UUID”；媒体若发布 UUID
  但与请求不一致，仍拒绝并打印实际值。

## 4.6 ufs146 处理

- `native_ufs_print_media_inventory()`：在 `native_owner_cache_prepare()` 入口打印
  每个窗口（label/offset/bytes/policy_uuid/verified）与每个 IOMedia
  （dev/name/uuid/bytes/所属窗口）。
- `configureVerification()`：每窗口打印 `bytes/policy_bytes/policy_uuid/vr_open/matched`
  与无匹配策略日志。
- `native_ufs_device_authorized()`：媒体有 `UUID` 时必须与请求/签名策略一致；
  媒体**没有** `UUID`（SystemOS 裸 APFS 窗口的情况）时，绑定到 provider 链上
  已验证 `NativeUfsBlock` 的签名策略 UUID，并要求它等于请求的 cache UUID；
  媒体 UUID 不一致仍拒绝并打印实际值。UUID 比较大小写不敏感。
- 新 patch `zzz-ufs146-media-inventory.patch`；ufs146 产物见 `docs/boot-ufs146.md`。
- **ufs146 实机结果**：SystemOS 窗口 `media_uuid=556915A0-…` 与 `policy_uuid` 一致、
  `verified=1`；`dyld_flags=0x8 bit3=1 cache_authorized=1 root_recheck=1 (no ignition)`；
  `boottask=73`，`panic=0`，backboardd(pid=55) exec。四个安全开关与
  `kona-skip-ignition` 的删除条件达成（待补 8 核行与 SpringBoard/backboardd 后续）。

## 5. 仍存在的风险 / 缺口（本地无法证明，需上机）

| 风险 | 说明 | 上机判据 |
| --- | --- | --- |
| `kona-cs-attach-nocheck` 去掉 | `ubc_cs_blob_add` 的历史失败是否在 dyld bit3 / 真实 owner 链下消失 | 串口无 `kona cs: cache blob add FAIL`，且用户态推进 |
| `kona-skip-ignition` 去掉 | pid1 是否因 dyld flags bit3 不再查询 `security.mac.img4.ignition_blob` | 日志出现 dyld bit3 置位；无 `ignition_blob` 阻塞 |
| `kona-allow-unverified` 去掉 | SystemOS APFS volume slice 的 IOMedia UUID 是否等于 `556915a0…` | `kona owner auth: … uuid=556915A0…` + `cache_authorized=1` |
| userdata 窗口一致性 | 策略按 `userdata.img` 签名；假设设备仍是最初刷入的同一 userdata | 上机串口 `NativeUfs: window … size=…` 与策略一致；`vr_open` 返回 0 |
| 早期 crypto | source corecrypto 在 UFS 窗口 prepare 时是否可用 | 无 `policy selection`/`owner signature` 失败日志 |

没有“缺固件/缺 Apple 私钥”阻塞：owner key 是本地生成的自有锚点，策略是
owner-signed，不依赖 Apple 签名材料。

## 6. 结论

授权链路的**本地可证部分已打通**：两个窗口都有 owner 签名策略、策略已链接进内核、
UFS 驱动会按容量选择策略并逐块校验、root/cache 授权 API 不再接受未验证设备。
是否真正置 dyld bit3 并越过 ignition，必须在 IN2020 上机验证；见
`docs/boot-ufs145.md` 的判据。

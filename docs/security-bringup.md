# Security bring-up status (IN2020, iOS 16.5 / 20F66)

This page is the authoritative list of integrity checks the bring-up image does
**not** perform, why they are missing, and what has to change before the port can
claim any of them. On this line two gaps are open: the UFS read path is
unauthenticated and the Image4 manifest inputs are placeholders. The AMFI
ConfigurationSettings skip is diagnostic only, and the rootauth and CS-attach
bypass patches are not part of this line (`porting.toml`, configuration and
diagnostics areas).

| Control | Current state | security_bypass | Restore condition |
| --- | --- | --- | --- |
| AMFI "No PMGR?" init | Formal prelink keeps the original AMFI init; the one-word skip runs only with `UNIXNU_DIAGNOSTIC_AMFI=1` | diagnostic build only | A PMGR provider (route A below) |
| VerifiedRoot block reads | `UfsVrStub.c` returns success without checking | yes | Signed owner-root policy + real VerifiedRoot archive |
| Image4 mix-n-match manifest | Placeholder `boot-manifest-hash` / `BNCH` bytes, no signed chain | yes | Owner AP ticket with a real manifest |
| Root volume authentication | No bypass patch on this line; `zzz-rootauth-bypass.patch` stays on the UFS bring-up branch | no | Signed root hash + system volume auth blob |

Do not describe any of these images as "verified", "passed AMFI", or "passed the
Image4 check". Booting past a gate without the input the gate exists to check is
not a pass.

## 1. AMFI: "AMFI: No PMGR?"

The iOS 16.5 `AppleMobileFileIntegrity` bundle panics with `AMFI: No PMGR?` from
`ConfigurationSettings.cpp:152` when it cannot find an Apple PMGR provider. The
reference 10-27 port works around this with a kernel-specific binary patch; on
this line that patch is a diagnostic build switch only.

Current handling:

- `profiles/os/ios-16.5-20F66/profile.toml` (UniXNU) has
  `[kernel.prelink] patches = []` and
  `diagnostic_patches = ["scripts/patch-amfi-skip-init.py"]`, so a formal
  prelink keeps the original AMFI init and relies on the prelinked PMGR nub.
- The script rewrites the executed tail at `0x4935914` (`bl 0x494e640`, word
  `0x9400634b`) to the enclosing function epilogue (`b 0x493586c`, word
  `0x17ffffd6`). The kmod-start trampoline is not on this path, which is why an
  earlier patch at `0x4942784` did not help.
- The patch is applied to the prelink candidate only when
  `UNIXNU_DIAGNOSTIC_AMFI=1` is exported; `scripts/unixnu/kernel.py` then adds
  `diagnostic_patches` to the patch list, records each script sha256 and writes
  `diagnostic_amfi` into the prelink key, so switching the switch forces a
  re-prelink.
- `[kernel.prelink] patches` / `diagnostic_patches` are **fork extensions**. They
  are not in the upstream UniXNU schema (`docs/reference/configuration.md` in
  this fork documents them as extensions), and upstream `UniXNU/UniXNU`
  `scripts/unixnu/kernel.py` has no code that reads them. A profile using these
  keys builds only with the `zhangp996/UniXNU` fork.

The owner has selected route A (a real PMGR provider) and it is in progress.
No PMGR provider is linked in this tree, so whether the prelinked PMGR nub
satisfies AMFI's init on hardware is 「待实测」; security_bypass=true stays until
route A verifies. Route B is the transitional mechanism only and must not be
described as an accepted end state.

### Route A (selected, in progress): a real PMGR provider

Status: selected and in progress. No PMGR provider is linked in this tree, and
no boot with the unpatched AMFI init has been recorded on hardware
(「待实测」); security_bypass=true stays until route A verifies.

Give AMFI the provider it asks for. Decomposition for SM8250 / kona:

1. **Kernel selection.** `CONFIG_XNU_SHENG_PMGR=y` in
   `configs/instantnoodlep_defconfig`; the kernel patch calls
   `sheng_pmgr_run()` after `bsd_bufferinit()`, and the build adds
   `-DXNU_SHENG_PMGR=1` to `bsd_init.o_CFLAGS_ADD`. The current tree has no such
   patch in `patches/xnu/series`, and `drivers/KonaUfs/UfsVrStub.c` in this
   repository defines `vr_open`, `vr_open_header`, `vr_verify_block` and a weak
   `boot_progress_poll` only — it carries no `sheng_pmgr_run`, while the
   `porting.toml` storage evidence records one. The catalog pins `KonaUfs` to a
   published commit that this shallow checkout cannot inspect: 「待实测」.
2. **Board package.** Add a kona platform-power component (port of the
   `ShengPlatformPower` / TB128FU bridge) that publishes the Apple PMGR provider
   the same way the reference boards do: no hardware reads or writes, explicit
   failure for unsupported power operations. Wire it through
   `[kernel].archives` and the component entry in `components.toml`.
3. **ABI audit.** Diff `ApplePMGR` / `IOPMGRGetProvider` expectations in the
   pinned `kernelcache` (`sha256 e6fa7559...` of the 8796.122.4 slice) against
   the provider; record the vtable and selector addresses in the component.
4. **Ordering.** The provider must exist before AMFI's configuration-settings
   call runs: `sheng_pmgr_run()` after `bsd_bufferinit()` is the reference
   ordering; do not move it after IOKit matching.
5. **ADT.** Keep `/chosen amfi-only-platform-code = 0`,
   `certificate-security-mode = 1`, `effective-security-mode-sep = 1`; restore
   `early_security_init` only when the AMFI kmod entry is identified (the kext
   has 0 symbols and a `(kmod_info*, void*)` start, so this remains a reversing
   task).
6. **Verification points.** (a) The link contains a strong `sheng_pmgr_run`;
   (b) the boot log has no `AMFI: No PMGR?` panic and no `_panic` checkpoint;
   (c) the kernel word at the old patch offset reads `0x9400634b` again (patch
   line removed, no ghost application from a stale prelink candidate);
   (d) AMFI starts as a kext and the sandbox / IOMobileGraphics / IOGPU pointers
   into it still pass the prelink pointer check; (e) a signed kext load is
   rejected by AMFI policy, which is the positive test the bypass cannot give.

Downgrade boundary: if the specification audit concludes that AMFI requires
the real ApplePMGR-class ABI, stop at the specification conclusion and let the
owner confirm whether a provider-level stand-in downgrade is acceptable. A
downgrade implementation must never be described as "passing AMFI", and
security_bypass=true stays.

### Route B (transitional): the diagnostic patch only

Route B is not an alternative end state. On this line the one-word patch is not
part of a formal image: the OS profile keeps `[kernel.prelink] patches = []` and
lists the script under `diagnostic_patches`, so it is applied only when
`UNIXNU_DIAGNOSTIC_AMFI=1` is exported. A diagnostic image must still be
recorded as a bypass:

- `porting.toml` `limits` / `next_action` name route A as the restoration and
  record the AMFI item as not implemented.
- The profile comment states the restore condition (PMGR provider exists, patch
  line deleted).
- The boot/payload report must carry `security_bypass = true`; the field does
  not exist in `boot.json`/`payload.json` yet, so adding it is a build-script
  change tracked in `next_action`, not part of this record-only round.
- The record must not say the image "passed AMFI verification".

Exit condition for route B: a strong `_sheng_pmgr_run` is in the link and an
effective Apple PMGR provider is published at the pre-AMFI point; then delete
`scripts/patch-amfi-skip-init.py`, rebuild the prelink/kernel/payload, and record
the route A verification list. Until that run exists, security_bypass=true
stays.

## 2. VerifiedRoot: UFS reads are not authenticated

`drivers/KonaUfs/UfsVrStub.c` is the bring-up replacement for the VerifiedRoot
probe the 10-27 reference links:

- `vr_open` (`:24`), `vr_open_header` (`:32`) and `vr_verify_block` (`:40`)
  return `0` without inspecting the image, key, nonce or block. The header even
  says `vr_xnu_crypto = { 0, 0 }`.
- `scripts/build-ufs-vr-stub.py` compiles that file from the KonaUfs component
  directory into `build/ufs-vr-stub/libUfsVrStub.a`.
- `scripts/build-xnu-4k-baseline.sh` force-loads that archive (`UFS_VR_STUB`) in
  the `XNU_NATIVE_UFS=1` branch, next to the real UFS archive (`UFS_ARCHIVE`,
  `libKonaUfs.a` or `libShengUfs.a`). The recorded line anchors (`:748-751`,
  `:740-747`) do not match the UniXNU checkout this record was checked against:
  「待核对」.

Consequence: UFS block reads on this image are **not authenticated**. APFS still
validates its own metadata and the volume UUID gate still runs, but that is not
block authentication and must not be recorded as such.

Symbol relation with the selected `VerifiedRoot` component:

- `board.toml` includes `VerifiedRoot`, but its archive
  `build/verified-root-xnu/libVerifiedRootProbe.a` is linked only when
  `XNU_VERIFIED_ROOT_PROBE=1` (the `OWNER_ROOT_PROBE` branch of
  `build-xnu-4k-baseline.sh`; the recorded anchor `:866-869` does not match the
  checkout this record was checked against, 「待核对」), and
  `configs/instantnoodlep_defconfig` does not set it.
- With the probe off, the stub is the **only** definition of `vr_open`,
  `vr_open_header` and `vr_verify_block`; the selected component resolves but
  contributes no code.
- If the real probe is enabled while the stub is still force-loaded, both
  archives provide strong definitions of the same three symbols and the link
  fails with duplicate symbols. Removing `UfsVrStub.c` from the archive (or
  gating it on the opposite switch) is part of enabling the real probe.

Weak `boot_progress_poll`:

- `NativeUfs.cpp` declares `void boot_progress_poll(void) __attribute__((weak))`
  and calls it behind `if (boot_progress_poll) boot_progress_poll();`. The
  recorded anchors (`:49`, `:2799`) do not match this checkout: 「待核对」.
- `UfsVrStub.c:49` defines an empty **weak** `boot_progress_poll`, force-loaded
  with the UFS archive. A weak definition always resolves, so the guard can
  never see a missing provider: on this line the strong provider is absent by
  construction, because `zzz-boot-progress.patch` is not in
  `patches/xnu/series` (it stays on the UFS bring-up branch), so the build still
  links, the pointer is non-NULL, and the poll silently does nothing. The
  external archive path (`BOOT_PROGRESS` in `build-xnu-4k-baseline.sh`; the
  recorded anchor `:890-893` is 「待核对」) is also skipped silently when the file
  is absent. Delete the weak definition when the stub goes away so a missing
  provider becomes a link error.

Restore condition: a signed owner-root policy exists, `XNU_VERIFIED_ROOT_PROBE=1`
links `libVerifiedRootProbe.a`, `UfsVrStub.c` and its weak
`boot_progress_poll` definition are removed, and a read of a known block fails
when its signature is corrupted. `porting.toml` also records a weak
`sheng_pmgr_run` in this stub; the file in this checkout does not define one:
「待核对」.

## 3. Image4: fabricated manifest inputs

`profiles/os/ios-16.5-20F66/profile.toml` sets the ADT /chosen properties the
AppleImage4 path reads:

- `mix-n-match-prevention-status = 0`
- `boot-manifest-hash = a5 * 48`
- `BNCH = 5a * 32`

(The recorded anchors `:180`, `:183` and `:186` do not match the UniXNU
checkout this record was checked against: 「待核对」.)

There is no signed manifest chain on this device: no AP ticket, no
iBoot-signed root hash, no system-volume auth blob. The bytes are placeholders.
The 2026-12-10 refpre9 run (md5 `72ff73a0`) booted past the mix-n-match gate with
them present; that only shows the gate had nothing real to compare. It is not
verification and must not be recorded as "passed the Image4 mix-n-match check".

Risk: any code path (or future record) that trusts these properties gets a
fabricated identity. The root authentication path is not bypassed on this line:
`zzz-rootauth-bypass.patch` is absent from `patches/xnu/series` and stays on the
UFS bring-up branch, where it is gated by `kona-allow-unverified=1`
(`porting.toml`, diagnostics area).

Owner-root path (when an owner device and ticket exist):

1. Extract the AP ticket from the owner device (e.g. `img4tool -e -o ticket.im4p`
   on the ticket, or the ticket from the owner's restore); do not commit it.
2. Parse the IMG4 manifest and read the real `boot-manifest-hash` and `BNCH`
   properties, and the manifest's mix-n-match status.
3. Replace the three placeholder values in
   `profiles/os/ios-16.5-20F66/profile.toml`, regenerate the ADT, rebuild and
   re-prelink.
4. Verify the emitted property bytes in `boot.json`/`payload.json` match the
   ticket, record the ticket's sha256 (not the ticket), and remove the
   `security_bypass` note for this control.
5. Once the signed root hash and system-volume auth blob are available, prove
   `FSIOC_KERNEL_ROOTAUTH` succeeds instead of logging; the bypass patch is not
   part of this line and must not be reintroduced to make that proof.

## Verification commands used for this record

```sh
# record and component pins
python3 scripts/porting-record.py check --device /opt/in2020/UniXNU-instantnoodlep
git -C /opt/in2020/UniXNU-instantnoodlep log -1 --format=%H -- drivers/KonaUfs

# the stub really returns success without checking
grep -n "return 0" drivers/KonaUfs/UfsVrStub.c

# the link inputs
grep -n "UFS_VR_STUB\|VERIFIED_ROOT_ARCHIVE" \
  ../UniXNU/scripts/build-xnu-4k-baseline.sh
```

/* Bring-up symbols for the KonaUfs driver that are not part of the VerifiedRoot
 * policy archive.
 *
 * ufs145 links the real owner-policy consumer (kits/VerifiedRoot/src/verified_root.c
 * + adapters/xnu_crypto.c and the signed OS/SystemOS manifests) through
 * build/ufs145-verified-root/libVerifiedRootProbe.a.  This file now only carries
 * the optional boot-progress observation symbols the read path references
 * weakly, so it must not define vr_open/vr_verify_block/vr_xnu_crypto.
 */
__attribute__((weak)) void
boot_progress_poll(void)
{
}

/* Boot-progress observation storage referenced by the live KonaUfs driver. */
unsigned char boot_progress_observation[4096];

# Process: branches, review and the record check

## Branch and review flow

Main is not protected yet. The owner plans to enable branch protection in the
GitHub UI; until it exists, the temporary process below stays in force. The
2026-12 history shows why it is wanted: nine consecutive `Device documentation`
failures between `92a7acb` and `0fb1d36` were pushed straight to `main` before
`2ad0e98` went green. A broken record therefore became the default branch for
every push in that window, and no reviewer saw the changes first.

The temporary flow, for every change including documentation:

1. Branch from `main` (`audit/...`, `fix/...`, `bring-up/...`).
2. Push the branch and open a pull request; do not push commits to `main`.
3. Wait for the `Porting record` job (`.github/workflows/porting-record.yml`)
   and any package workflow to be green on the branch head. Fix the branch, not
   `main`.
4. Merge only after review and green checks; delete the branch.
5. If a merge has to be reverted, revert on a branch and repeat the checks.

Branch protection will replace this temporary process once the owner enables
it in the GitHub UI: **Require a pull request before merging**, **Require status
checks** with `Porting record` selected, force pushes and branch deletion
blocked, and **Require conversation resolution**. Until that switch is on,
continue with the temporary flow above and do not describe the repository as
protected. The settings live in GitHub, not in this repository; after they are
enabled, every change goes through a branch and a pull request, and merges only
after the required check is green.

## The record check and its catalog

The default branch check runs `scripts/porting-record.py check` from the port
core fork (`zhangp996/UniXNU`) because the upstream `UniXNU/UniXNU` catalog has
no `KonaUfs` or `QcomXnuUsbDebug` entry and the checker rejects the board's
selection as unknown. The upstream reusable workflow
`UniXNU/UniXNU/.github/workflows/porting-record.yml@main` hardcodes the upstream
catalog and cannot resolve this board today.

That makes the check self-referential in one respect: the same owner maintains
the device record and the catalog it is validated against. Two gates limit the
damage, and both run in `.github/workflows/porting-record.yml`:

1. `porting-record.py check` validates structure, identity, area coverage and
   changed-path ownership.
2. A follow-up step verifies every selected component's `revision` exists in its
   GitHub repository (`GET /repos/{owner}/{repo}/commits/{sha}`), so the catalog
   cannot pin a commit that was never published. The checker itself grows the
   same validation as `--verify-components`; the workflow keeps the standalone
   step so it works against any catalog revision.

Exit condition for the fork: once upstream `components.toml` carries `KonaUfs`
and `QcomXnuUsbDebug`, replace the local job with
`uses: UniXNU/UniXNU/.github/workflows/porting-record.yml@main` and drop the
fork checkout.

## Component pins

A component is only reproducible when its `revision` is a full 40-hex commit
that exists in `repository`. `KonaUfs` is built from this device repository
itself (there is no upstream `UniXNU/KonaUfs`), so `components.toml` pins
`zhangp996/UniXNU-instantnoodlep` at the last published commit that contains
`drivers/KonaUfs/UfsVrStub.c`. Local bring-up commits that are not pushed yet
cannot be pinned; push them and re-pin instead of recording a short or invented
sha.

The current driver does not build from the pin alone: the bring-up tree carries
`31c35ba`, `0261b27`, `79f89d1`, `c4de1df` and `8babc8c` on top of `c68e66d`
in `drivers/KonaUfs`. Until those are pushed, build the driver with the
`--local-module` override (`KonaUfs=../UniXNU-instantnoodlep`) or a local feed
entry, which the tooling records as `local (--local-module)`; do not pin a
commit that is not public.

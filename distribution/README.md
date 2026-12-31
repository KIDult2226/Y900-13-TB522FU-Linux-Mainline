# Full-rootfs release distribution

This directory adds long-lived GitHub Release distribution for the existing `rootfs-full` kit. It does not change its layout or the Actions workflow. It never flashes a device. The downloader restores the original kit directory, then runs the existing `flash/arch/install-full.py verify` check.

## Safety and publication gates

- The normal Actions artifact remains a short-lived build handoff; this path is for a separately reviewed public release.
- A human must inspect the **actual kit files**, provenance and redistribution rights. `approval-template` only writes `approved: false`; it is not approval. The uploader accepts only an approval file whose exact path/hash map equals the kit's verified `SHA256SUMS`. It never uploads a directory glob or arbitrary file.
- Do not include `vendor/`, prepared/device-specific images, EDL/UBL loaders, unfiltered calibration/EEPROM dumps, Android data, credentials, private source/models, logs or screenshots. The candidate rootfs contains only the separately documented, hash-pinned factory sensor-calibration records; this is not publication approval. Any prepared image still stays private, and no release may be created until provenance, privacy and redistribution rights are independently reviewed.
- `draft` creates a draft only and uploads the manifest plus split tar volumes. Each volume is capped at 1900 MiB by default (always <= 2 GiB). It refuses to overwrite an existing work directory/release. It does not promote.
- `verify-draft` downloads the draft with `gh`, checks the exact asset set, volume hashes, concatenated archive hash and every kit SHA-256, then writes a verification report. `promote` is a separate command and requires `--promote` plus a matching report. Promotion is still a human-controlled action and must only happen after all acceptance gates pass.
- Public `download` uses unauthenticated GitHub API and browser-download URLs, requires an exact tag that is neither draft nor prerelease, checks each volume and full archive, rejects unsafe archive entries, then checks the restored kit. A same-release `SHA256SUMS` detects corruption, not a malicious publisher; verify release identity/provenance through an independent trusted channel.
- No release upload/promotion or board operation is performed as part of local tests.

## Commands

Use Python 3.11+ and `gh` only for draft operations. Run from the repository root (or use absolute paths).

```bash
# Build an inventory for review; edit only after inspecting every item.
python3 distribution/y900_full_release.py approval-template /path/to/unpacked-kit \
  --tag '<new-tag>' --output /path/to/private-approval.json
# In the approval file, set approved=true and reviewed_by; retain the exact files map.

# Create a new draft and upload only those reviewed files, packed as bounded volumes.
python3 distribution/y900_full_release.py draft --repo KIDult2226/Y900-13-TB522FU-Linux-Mainline \
  --kit /path/to/unpacked-kit --approval /path/to/private-approval.json \
  --work /tmp/opencode/y900-full-release-stage

# Separate gate: fetch the draft back and verify it.
python3 distribution/y900_full_release.py verify-draft \
  --repo KIDult2226/Y900-13-TB522FU-Linux-Mainline --tag '<new-tag>' \
  --work /tmp/opencode/y900-full-draft-check --report /path/to/private-verified-report.json

# Explicit final action, only after acceptance and release authorization.
python3 distribution/y900_full_release.py promote \
  --repo KIDult2226/Y900-13-TB522FU-Linux-Mainline --tag '<new-tag>' \
  --report /path/to/private-verified-report.json --promote

# Public, anonymous client path; exact stable tag, no token required.
python3 distribution/y900_full_release.py download \
  --repo KIDult2226/Y900-13-TB522FU-Linux-Mainline --tag '<stable-tag>' \
  --work /tmp/opencode/y900-full-download --output /path/to/new-empty-kit-dir
```

Offline volume tests can be run without a real kit using the test fixture:

```bash
python3 -m pytest -q distribution/test_y900_full_release.py
```

## Offline test record

Host-only results for this increment (no GitHub upload, release mutation, network download or device access):

- `python3 -m pytest -q distribution/test_y900_full_release.py` — **6 passed**. This exercised multi-volume split/reassembly/restoration, missing-volume rejection, tamper rejection, >2-GiB volume rejection, archive path traversal rejection, and unapproved/overbroad approval rejection.
- `python3 -m py_compile distribution/y900_full_release.py distribution/test_y900_full_release.py` — passed.
- `git diff --check -- distribution` — passed.
- `python3 -m pytest -q tests/full` — **74 passed**, including the repaired sudoers install-mode/owner/visudo test and a fixture proving that Q6APM/PRM module entries are retained by the generic kernel archive extractor.
- Combined `python3 -m pytest -q distribution/test_y900_full_release.py tests/full` — **80 passed**. This run used a private temporary directory via `TMPDIR`; no ARM64 CI, real rootfs staging, board operation, GitHub upload or release mutation was performed.

No real multi-gigabyte kit, GitHub draft/public endpoint, or anonymous CDN response was exercised here. The local fixture proves code paths and failure behavior, not release accessibility or the full kit's acceptance.

For an actual candidate, first use the existing independent audit procedure in `ACCEPTANCE.md` on the unpacked artifact. Check actual files, workflow/run/source identity, package drift and license/privacy evidence. Do not claim board validation from host-side distribution tests. Any later `prepare` output is device-specific; flashing writes `boot_b` and **overwrites `userdata`**, destroying its existing contents. Preserve separate personal-data and factory recovery backups; restoring GPT/boot_b does not restore userdata. Never use the automatic downloader as an auto-flash mechanism.

## Asset format

The GitHub Release has one small `y900-full-kit.manifest.json` and ordered `y900-full-kit.tar.partNNN` files. The manifest records exact byte lengths and SHA-256 for each volume and for the concatenated tar. The tar contains the original kit tree, including its unchanged `SHA256SUMS`; restoration validates all paths and checksums before reporting success. The tar is intentionally uncompressed because the root image is already zstd-compressed and the archive is split as a streaming operation.

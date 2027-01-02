# qdl-rs verified GPT / bounded read patch

Patch target is pinned to qdl-rs source commit
`6f9d0e2435dae819e631b041377ae75073fcb633` (upstream repo's local checkout
used for this work). Do not apply it to another revision without rebasing and
re-running synthetic tests.

The patch preserves existing commands and adds:

- `verify-gpt`: raw-reads the protective MBR, primary header/entry array, then
  the primary header's backup LBA and backup entry array. Verifies each header
  CRC32, both entry-array CRC32 values, reciprocal header LBAs, matching disk
  GUID/usable geometry/entry metadata, identical arrays, partition bounds, and
  non-overlapping ranges. It doesn't require an unrelated total-capacity API:
  the advertised backup header must be actually readable and reciprocal.
- `dump-gpt -o DIR`: validates first, then stores the exact protective MBR,
  primary/backup headers and both entry arrays plus `GPT-BACKUP.txt`, refusing
  to overwrite an existing directory.
- `dump-prefix NAME --sectors N --output FILE`: streams only a partition prefix;
  bounded by the named GPT partition and never buffered as a whole in host RAM.
- `read-raw --start-sector N --sectors N --output FILE`: explicit bounded raw
  read, also capped at 16384 sectors and bounded by the verified backup GPT LBA.
- USB `--serial-no` matching rejects duplicate matching EDL devices instead of
  silently opening the first one.

The existing `write PART FILE` is unchanged. Its source computes
`ceil(file_len / sector_size)`, checks this count against the GPT partition
length, then calls `firehose_program_storage` for that count starting at the
partition's GPT `starting_lba`. The installer accepts only sector-aligned
images, so qdl-rs programs exactly the image length, not the rest of userdata.
It separately reads back exactly the written number of sectors with
`dump-prefix`; no full userdata readback is performed.

## Build

Prerequisites on the Linux workstation:

- `git`, Rust/Cargo toolchain with `rustfmt` and `clippy` (`rustup component add rustfmt clippy`), `pkg-config`, and `libudev` development headers (e.g. `systemd-libs` on Arch, `libudev-dev` on Debian/Ubuntu).

Use a disposable source copy of upstream [`qualcomm/qdlrs`](https://github.com/qualcomm/qdlrs) pinned to the exact commit:

```bash
git clone https://github.com/qualcomm/qdlrs.git qdl-rs-work
git -C qdl-rs-work checkout 6f9d0e2435dae819e631b041377ae75073fcb633
TMPDIR=/tmp/y900-qdl-patch-tmp \
CARGO_TARGET_DIR=/tmp/y900-qdl-patch-cargo \
  bash flash/arch/build-qdl-rs-patched.sh --online ./qdl-rs-work
```

For reproducible offline builds when Cargo's locked dependencies are already cached locally (default mode omits network access):

```bash
git clone --no-hardlinks /path/to/local/qdl-rs-source qdl-rs-work
git -C qdl-rs-work checkout 6f9d0e2435dae819e631b041377ae75073fcb633
TMPDIR=/tmp/y900-qdl-patch-tmp \
CARGO_TARGET_DIR=/tmp/y900-qdl-patch-cargo \
  bash flash/arch/build-qdl-rs-patched.sh ./qdl-rs-work
```

The build script never changes system-installed software. The result is
`.../cargo-target/release/qdl-rs`; bundle that executable with
`flash/arch/flash-full.py`, the EDL loader, `root-image`, and `boot-image`.
Do not bundle GPT snapshots: the installer reads and backs up the live GPT.

Validation done in the isolated source copy: `cargo fmt --check`, offline
release build, offline tests (including synthetic reciprocal GPT, CRC failure,
partition overlap), and clippy with warnings denied. No USB device was probed.

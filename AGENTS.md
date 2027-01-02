# Y900 porting repository agent entry

Read the matching playbook before any Y900/TB522FU install, update, verification or rollback task:

- **[.agents/skills/y900-porting/SKILL.md](.agents/skills/y900-porting/SKILL.md)** — Y900/TB522FU 专用移植交接（主机/板端边界、路线 A/B、硬件/固件/内核、验收与回退）。
- **[.agents/skills/universal-touch-desktop/SKILL.md](.agents/skills/universal-touch-desktop/SKILL.md)** — **非 Y900** 的任意 Linux 触摸屏设备（`aarch64` / `x86_64`）：复现 niri + Dux Shell/Files/插件/虚拟键盘。
- **[docs/FULL-ROOTFS.md](docs/FULL-ROOTFS.md)** — 完整首装；**[docs/UPDATE.md](docs/UPDATE.md)** — 日常软件与内核更新；**[docs/REPRODUCE.md](docs/REPRODUCE.md)** — 手工复现（2.1–2.9）与换发行版；**[docs/maintainer/BUILD-AND-RELEASE.md](docs/maintainer/BUILD-AND-RELEASE.md)** — 维护者构建、打包与发版契约。
- **[README.md](README.md)** — 线 A（Y900 硬件与专用软件）与线 B（Universal 通用软件）总入口。

Key rules:

- Never run board write/reboot commands from an ordinary host; verify `uname -m = aarch64`, `/etc/tb522fu/board = lenovo-tb522fu`, and the target block device before touching `boot_b`/`userdata`.
- Do not hardcode release date tags, userdata LBA/size, PARTUUID/root-id, RAM-size ZRAM thresholds, usernames, or private paths. Use `flash/arch/board/self-update.sh --plan` and parse each device's own GPT.
- **Y900 never compiles**: the tablet only installs prebuilt releases/packages, runs tests and captures logs. Builds run on GitHub-hosted Actions (`ubuntu-24.04` / `ubuntu-24.04-arm` / `ubuntu-latest`, never `self-hosted` or Y900 runner), or on the maintainer workstation for small test builds (and as fallback for full kernel releases via `flash/arch/board/publish-host-kernel-release.sh` when GitHub-hosted builds cannot run).
- **Test on Y900 through distribution only**: install via pacman (signed `[dux-aarch64]` + `[y900-device]`; optional `[y900-local]` for developer staging; or `pacman -U` on release `.pkg.tar.zst`) or kernel `self-update.sh`; new installs use the new signed-repo rootfs, existing systems migrate per `docs/pacman/MIGRATION.md`; never `scp`/`rsync` over system files. Delete test backups/temp files only after tests pass, then commit and push.
- Kernel updates must include same-release NPU/IRIS/camera/AON/PM3 companion assets (`self-update.sh` handles this automatically).
- **Batch landing first**: land host-verified code, recipes and docs into `main` immediately; mark unverified board items `pending-board`. Bundle ready packages into one cumulative GitHub-hosted release rather than per-item prerelease chains. Parallelize independent subsystem checks on the board while serializing exclusive resources (pacman, reboot, media links, input injection).
- Only touch `boot_b`/`userdata` on an unlocked B-slot device with verified backups. Never force-push, auto-publish, or trigger CI without explicit user authorization.
- Report unperformed board steps as blocked; never claim board validation without actual board output.

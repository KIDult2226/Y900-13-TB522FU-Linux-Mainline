# 公开发布策略 / Public release policy

适用于 `KIDult2226/Y900-13-TB522FU-Linux-Mainline` 及配套的 Y900/TB522FU 公开 release。

1. **必须带可直接安装的二进制资产**，不能只发源码。至少包含预编译 `.pkg.tar.zst`、固件或 runtime tar、安装或自更新脚本，以及 `SHA256SUMS`。源码同步留在公开仓库（`packages/`、`flash/arch/`、`audio/`、`npu/` 等）或公开源码包里。
2. **release notes 必须中英双语**：写明版本、资产清单、安装与回退命令、适用设备范围、许可与不担保声明、已知限制。
3. **硬件资源不得只留在私有仓库**：驱动、服务、固件、runtime、相机/音频/NPU/充电旁路/手写笔/电源/PPD/传感器/systemd/udev/内核 companion 都要进公开仓库或公开 release。私有 `y900-local-pkgs` 仅作临时开发 staging，不能成为公开教程的前置条件。
4. **标清设备系列与隐私边界**：每个资产和文档都注明适用型号（如 Lenovo Y900 13 / TB522FU / SM8750）；可以纳入确实影响硬件功能、路径明确且经隐私/字节级审查的工厂校准值，但不收录校准旁带的唯一序列号/MAC、运行期用户 state、人脸模板、密钥、令牌、聊天或位置等隐私数据。原厂/第三方二进制按原权利人许可分发，不提供担保。
5. **Y900 平板绝不编译**：资产只在工作站或 GitHub-hosted runner 预编译；平板只下载、校验、安装、测试和抓日志。
6. **教程只依赖公开源**：`docs/REPRODUCE.md` 的公开步骤只能引用公开仓库/release 资产；`[y900-local]` 仅作开发机可选缓存源。
7. **发布前检查**：校验全部 `SHA256SUMS`、跑通安装脚本 `bash -n` / `--help`、确认中英 notes 和资产名与教程命令一致；至少在一台 Y900 上按 release/pacman 路径验收并清理测试临时文件。

English summary: every public Y900 release ships ready-to-install binary assets (prebuilt pacman packages, firmware/runtime tarballs, install/update scripts, `SHA256SUMS`), bilingual Chinese/English release notes, and public source recipes. Hardware-specific resources must not stay private-only (`y900-local-pkgs` is staging only). Never compile on the Y900 tablet; mark device-series scope, preserve audited functional factory calibration, and exclude unique serials, credentials and personal data.

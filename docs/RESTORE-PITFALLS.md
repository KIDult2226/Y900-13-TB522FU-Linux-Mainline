# 其它用户还原时踩过的坑（现场反馈对照）

[返回 Hub](../README.md) · [复现教程](REPRODUCE.md) · [已知问题](KNOWN-ISSUES.md) · [硬件矩阵](HARDWARE-MATRIX.md)

这里汇总其它 Y900 用户按本仓库还原时遇到的问题，并标出哪些已经在仓库/config 模板里写清、哪些只是截图里的临时办法、哪些仍需要私有组件或上游修复。不要把这里的临时 workaround 当成所有版本的默认配置；先按 [REPRODUCE.md](REPRODUCE.md) 和当前 release 的状态执行。

## 0. 本次新增/修正的模板速查

以下模板默认不自动安装到系统，按需从仓库 checkout 复制（`REPO` 指 `y900-porting` 根目录；`configs/y900/niri/config.kdl` 与 `configs/y900/dms/settings.json` 按 `configs/y900/README.md` 整体使用）：

```bash
sudo install -Dm644 "$REPO"/configs/y900/system/etc/locale.conf /etc/locale.conf
sudo install -Dm644 "$REPO"/configs/y900/system/etc/systemd/logind.conf.d/90-y900-power.conf \
  /etc/systemd/logind.conf.d/90-y900-power.conf
sudo install -Dm644 "$REPO"/configs/y900/system/etc/UPower/UPower.conf.d/90-y900-lowbat.conf \
  /etc/UPower/UPower.conf.d/90-y900-lowbat.conf
sudo install -Dm644 "$REPO"/configs/y900/system/etc/tmpfiles.d/y900-s2idle.conf \
  /etc/tmpfiles.d/y900-s2idle.conf
sudo systemd-tmpfiles --create /etc/tmpfiles.d/y900-s2idle.conf
```

`configs/y900/system/etc/systemd/system/tb522fu-hexagonrpcd-resume.service` 仅在机器已有私有 `tb522fu-hexagonrpcd.service` 时复制并启用。

## 1. 系统启动与关机

| 问题 | 原因 | 仓库现状 / 处理 |
|---|---|---|
| 关机卡 1–3 分钟，出现 `A stop job is running for Session 1` | 旧 `tty1` 的 `getty` 直接拉起 `niri`，session scope 与 greetd/显示栈互相等待 | `docs/REPRODUCE.md` 2.8.1 已明确：启用 `greetd`/`dux-greeter` 前执行 `sudo systemctl disable getty@tty1.service`（或用 `tuigreet`/`dms-greeter` 统一管理登录）；不要同时让 getty 和 greeter 抢 tty1。 |
| 关机常需约 16 秒 | `niri.service` 及用户级 `app-*@autostart.service` 收到 `SIGTERM` 不退出，等默认用户级 `TimeoutStopSec=10s` 后 `SIGKILL`；普通 niri 26.04-2、dux r3194/r3195 均可见 | **尚未根治**。临时缓解是给相应用户级 unit 加 `TimeoutStopSec=3s` drop-in；仓库不默认安装这种缩短超时的配置，避免应用未保存数据被提前杀。示例：`~/.config/systemd/user/niri.service.d/TimeoutStopSec.conf`，内容第一行 `[Service]`、第二行 `TimeoutStopSec=3s`，然后 `systemctl --user daemon-reload`；仅在你确认应用能接受短超时后启用。 |
| 串口操作常卡死或刷屏 | 热 unbound 驱动、外层 `timeout` 截断正在交互的命令、未设置 `raw -echo`、盲目发送控制字符 | 仓库未单独整理串口禁令；请按下面 10 条执行。**唯一可靠的强制恢复是长按电源键约 15 秒重启**，不要反复发 Ctrl-C/Ctrl-D 或热拆驱动。 |

**串口操作 10 条**

1. 不在正在使用/挂载的驱动上热 `unbind`；先停引用它的服务，必要时直接重启。
2. 不用外层 `timeout` 切断正在等待返回的串口命令；发送脚本要能读到完整回执。
3. 先用 `stty -F /dev/ttyGS0 raw -echo`（或等效 `socat` raw 参数）关闭回显和行规程，避免回送刷屏。
4. 不盲发整段控制字符/粘贴块；逐行短命令，等待提示符再输入。
5. 串口 getty 做 root 自动登录会拖慢启动约 26 秒；不要给 `serial-getty@ttyGS0.service` 加 `--autologin root`，用普通 `login`。
6. 串口和桌面不要同时抢同一个 tty；用 greetd 管理登录时禁用直接的 `getty@tty1`。
7. 通过串口执行 `reboot`/`poweroff` 后立即停止发送字符，等断链或明确回执。
8. 不通过串口传大文件/二进制；用网络（SSH/`y900-run`）或 `adb`/UFS 传输。
9. 修改内核、DT、驱动后先确认没有依赖热插拔的进程，再重启。
10. 出现卡死先停止发字符并检查串口进程/占用；仍无响应再长按电源键 15 秒，不要连续强制重启。

## 2. 电源、电池与充电

| 问题 | 原因 | 仓库现状 / 处理 |
|---|---|---|
| 电量显示 0%、`qcom-battmgr -110` 刷屏 | **旧内核**里 `&i2c5`（QUPv3_1 SE5）被 Linux 误当普通 I2C 探测，破坏 ADSP charger_pd 电量计访问；现场曾用 `90-y900-adsp-order.conf` + `y900-adsp-load.service` blacklist/延迟加载 `qcom_q6v5_pas` 做阶段 workaround | 当前主线已用删除 `&i2c5 { status = "okay"; }` 的 DTS 修复（`KIDult2226/linux y900/loom10` 提交 `970ecc566`，release `y900-loom10-20261229-i2c5-fix`，`y900-porting-services 1.0.0-24` 移除旧 ADSP guard）。**不要在新内核照抄旧的 blacklist/延迟脚本**；仍见 `a94000.i2c`/battmgr -110 请先确认实际 Image/DTB 和 `uname -r`，升级到含该修复的 release。旧的 `y900-adsp-order.conf`/`y900-adsp-load.service` 不是本仓库默认文件。 |
| 插 PC 一插就关机 | UPower 默认临界动作是 `HybridSleep`，低电时触发挂起/休眠链失败 | 已补模板 `configs/y900/system/etc/UPower/UPower.conf.d/90-y900-lowbat.conf`（`CriticalPowerAction=Suspend`、`AllowRiskyCriticalPowerAction=true`）。截图中 `y900-lowbat-guard`（≤3% 且连续两次非充电才 poweroff）**不在公开仓库默认包内**；需要更强制兜底时请自行做测试后部署，或先保留 UPower 的 Suspend。 |
| 一晚掉电 60%、挂起几秒就醒 | 系统进入 `deep` 而不是 `s2idle` | 已补模板 `configs/y900/system/etc/tmpfiles.d/y900-s2idle.conf`（`w /sys/power/mem_sleep - - - - s2idle`）。安装后执行 `sudo systemd-tmpfiles --create /etc/tmpfiles.d/y900-s2idle.conf`，用 `cat /sys/power/mem_sleep` 确认 `[s2idle]`；重启后再查一次。 |
| 按电源键直接关机 | logind 默认 `HandlePowerKey=poweroff`；niri 侧 `XF86PowerOff` 绑定未生效或被 logind 抢走 | 已补模板 `configs/y900/system/etc/systemd/logind.conf.d/90-y900-power.conf`，与参考机一致：`HandlePowerKey/HandleSuspendKey/HandleLidSwitch/IdleAction=ignore`（由 niri 的 `XF86PowerOff` 绑定与 `y900-lid-accept` 接管；若不用 `y900-lid-accept` 可改 `HandleLidSwitch=suspend`）。`configs/y900/niri/config.kdl` 已有 `XF86PowerOff` → `tb522fu-media-key` 绑定；需要 `dux-lenovo-extras` 安装 `~/.local/libexec/tb522fu-media-key`。装好后 `systemctl daemon-reload` 或重启 logind。 |
| 充到 80% 后仍继续充（79%→83%） | ADSP 固件的 `PD_PPS` 满电再协商循环；属固件层问题（S7 未闭合） | `docs/CHARGING.md` 已说明：不要把 80 设为阈值，保持 70/100；实验性自动满电旁路已在 `y900-porting-services 1.0.0-15` 移除，公开包不提供。80% 自动旁路属于用户本地扩展，固件根因仍待修。 |
| 旁路按钮显示 `locked`/`充电控制器版本不匹配` | `/etc/y900-bypass-pm5` 缺失，或升级后 controller identity 变化（marker 覆盖的脚本/unit 改变） | `packages/y900-porting-services/README.md` 和 `docs/CHARGING.md` 已有说明：marker 不随包自动创建/刷新。按文档在确认物理 PM5 验收后重建：`sudo sh -c 'printf "lenovo-tb522fu:connected:%s\\n" "$(/usr/local/libexec/y900-bypass-bar identity)" > /etc/y900-bypass-pm5'`，再 `chown root:root`、`chmod 0644`。 |
| 旁路点击无反应、显示 `blocked`/`供电余量不足` | 在 `PD_PPS` 直充时 `input_current_limit` 只报 200 mA，而 `current_max` 仍是真实上限 | 公开配方源码已在 `common.sh` 新增 `usb_input_limit()`（取正数的 `input_current_limit` 与 `current_max` 较大值），并用于 `y900-bypass` 与 `y900-bypass-bar` 的 `adapter_limit()`。注意：冻结板端与 `y900-device-support-20261230` 里的 `y900-porting-services 1.0.0-24` 打包产物尚未包含该函数，下次 bump `pkgrel` 重建后生效。如果 `current_max` 也不足，属于固件/适配器能力问题，不应绕过能力检查。 |

## 3. 音频、相机、NPU、传感器

| 问题 | 原因 | 仓库现状 / 处理 |
|---|---|---|
| 没声音 / 无 TB522FU 声卡 | 缺少新格式固件（SKTune/ACF） | 安装公开 release `y900-device-support-20261230` 的 `y900-audio-firmware 1.0.0-10`（SKTune bc25 `TB522FU-skt-tplg.bin` `8efa4d5a…` + `aw88461_acf.bin`；源码与哈希见 `audio/firmware/README.md`），重启或重载音频后用 `aplay -l`/PipeWire 检查。 |
| 切到 Dolby DAP 后像没声音 | DAP 输出比直连低约 10–16 dB，且默认把音量控制卡到 sink 45 | 这是 Dolby 路由/增益策略，不是硬件故障。默认保持直连 sink 46；切到 Dolby 前先执行 `wpctl set-volume 46 0.9`（以 `wpctl status` 实际编号为准），再 `wpctl set-default 45`。`y900-dolby-dap 1.0.0-7` 负责 profile 与热切（含 `loud` 后处理链），不自动改默认 sink。 |
| `cam --list` 无相机、开机服务被 skip | `self-update.sh` 更新 companion 时可能覆盖相机/AON unit；旧 unit 的 `ExecCondition` 会因显示未就绪跳过整个服务 | 仓库已提供修复后的 `configs/y900/system/etc/systemd/system/tb522fu-camera-loom10.service` 和 `tb522fu-aon-cam.service`；从仓库/`overlay-local` 恢复后 `sudo systemctl daemon-reload`，再 `systemctl enable --now tb522fu-camera-loom10.service tb522fu-aon-cam.service`。不要只重新安装内核模块而漏掉 unit。`self-update.sh` 会安装 release companion，但旧本地 unit 覆盖层可能残留；按 `docs/CAMERA-IFE980-FD.md` 核对。 |
| `duxcamera` 报 `FD route setup failed` / 无相机 | FD 配置缺失（或回退 Braun 后残留配置） | `packages/y900-fd-3a/README.md` 已列出：确认 `/etc/modprobe.d/90-y900-camera-fd.conf` 和 `/etc/systemd/system/y900-camera-broker.service.d/10-fd.conf` 存在；当前公开 `y900-fd-3a` 包含 FD 默认 drop-in，安装/升级后检查 `pacman -Q y900-fd-3a` 与 `systemctl status y900-camera-broker`。回退 Braun 时删除这两个文件并 `systemctl daemon-reload`、重启；不要把 FD 和 Braun 的 drop-in 混用。 |
| NPU verify 失败、无 `/dev/fastrpc-cdsp` | 重启后 NPU 未自动激活，或未装匹配内核的 NPU bundle | `npu/README.md` 已有完整步骤：先按匹配 `uname -r` 的 `linux` release 安装 companion/NPU bundle；手动 `sudo systemctl start y900-npu-activate@<user>`（或 `y900-npu enable`），再 `y900-npu status`/`ls -l /dev/fastrpc-cdsp`。`/etc/tb522fu/board` 必须为 `lenovo-tb522fu`。`y900-npu-ready@<user>` 只是可选登录便利。 |
| 自动亮度不变 / 手调后不再自动 | 锁屏或面板熄灭时安全门不写入；手动改亮度会按设计 latch 到 `paused` | 这是 `configs/y900/ambient/tb522fu-ambient` 的设计（`docs`/`configs/y900/README.md` 已写）。解锁后运行 `tb522fu-ambient resume`（或 `systemctl --user restart tb522fu-ambient.service` 后确认 `status`）；锁屏/关屏时不改亮度是预期。 |
| 挂起唤醒后 `tb522fu-hexagonrpcd` 为 inactive | 原 unit 只有 `Conflicts=suspend.target`，没有 resume 恢复钩子；SSC 传感器依赖私有 hexagonrpcd | 已补**可选模板** `configs/y900/system/etc/systemd/system/tb522fu-hexagonrpcd-resume.service`（`After=suspend.target`、`WantedBy=suspend.target`，`try-restart tb522fu-hexagonrpcd.service`）。它依赖私有 `tb522fu-hexagonrpcd.service`/SSC 配置，公开仓库不安装也不启用；有该私有组件的机器可复制并 `systemctl daemon-reload && systemctl enable tb522fu-hexagonrpcd-resume.service`。 |
| `ssccli no light sensor` / 改 sensor 配置后不生效 | ADSP 只在启动时读取 sensors PD，运行中不热读 | 必须**整机重启**，不能只 `systemctl restart` 某项服务；并确认你使用的是自己的设备转储的 SSC 配置（公开仓库不包含逐机传感器转储）。 |

## 4. 桌面、输入法与外观

| 问题 | 原因 | 仓库现状 / 处理 |
|---|---|---|
| 虚拟键盘半透明、按键残影、拖动拖影 | 首帧 damage 不足 | 这是 Dux Shell QML 侧的修法：`KeyboardWindow.qml` 设置 `cached: false`，用 16ms Timer 翻转全屏透明 Rectangle 强制 damage。公开 `y900-porting` 不存放该 QML 源码；使用对应 Dux Shell fork/release 中的修复版本（或反馈关联到 Dux 仓库），不要只改配置试图消除残影。 |
| bar popout 关闭时阶梯拖影 | 帧队列在 popout 关闭前没有等待合成完成 | 已在模板 `configs/y900/niri/config.kdl` 的 `debug {}` 加入 `wait-for-frame-completion-before-queueing`；安装模板后 `niri validate`，重登/重启 niri 生效。 |
| 无法输入中文、万象方案无候选 | 未安装 `fcitx5-rime`/`librime`；改 profile 时运行中的 fcitx5 会覆盖/回写 | `REPRODUCE.md` 2.8 已安装 `fcitx5` 等，但未安装 Rime 引擎；补装 `fcitx5-rime librime fcitx5-gtk`（并放入自己的万象/语法模型），先 `systemctl --user stop fcitx5` 再改 profile，执行 `rime_deployer --build`（路径随发行包），再启动。不要保存已被运行中 fcitx5 覆盖的旧 profile。 |
| 虚拟键盘输入法按钮切不动 | 旧 Dux shell 没有 `cycleInputMethod`，退到 Ctrl+Space 后无法循环 | 需要 Dux Shell fork 的 `fcitx-support.js` 补丁（DMS `getGroups → setCurrentIM` 循环）；公开 `y900-porting` 不含 Dux QML 源码，使用修复后的 Dux 构建或向 Dux 跟踪该问题。`configs/y900/niri/fcitx.kdl` 只保证 `Ctrl+space` 经 `fcitx5-remote -t` 切换，不提供循环按钮。 |
| 托盘图标显示紫黑棋盘格 | 图标主题指向未安装的 `dux-icons`/`Tela-circle-dark`，或切换 Rime 后缺 `fcitx-rime.svg` | 已把模板 `configs/y900/dms/settings.json` 的 `iconThemeDark/iconThemeLight` 与 `configs/y900/niri/config.kdl` 的 `QS_ICON_THEME` 统一为系统自带的 `Adwaita`。若你确实安装了自己的图标主题可替换；Rime 切换按钮缺图标时补 `fcitx-rime.svg` 到当前图标主题（或为 fcitx 状态图标使用已有主题）。 |
| DMS 界面变英文或字体异常 | `/etc/locale.conf` 没设置中文 locale；只依赖 niri 环境不够 | 已补 `configs/y900/system/etc/locale.conf`（`LANG=zh_CN.UTF-8`、`LC_CTYPE=en_US.UTF-8`）。确保已生成对应 locale（`/etc/locale.gen` + `locale-gen`），安装到 `/etc/locale.conf`，重启 `dms.service`/重新登录后生效；不要同时设置 `GTK_IM_MODULE`。 |
| 时区不对 | 缺少 `/etc/localtime`/NTP 设置 | 执行 `sudo timedatectl set-timezone Asia/Shanghai`（按实际时区）并确认 `timedatectl`；不需要把时区文件存进仓库。 |
| 音量键方向相反 | `y900-porting-services` 升级覆盖了本地改过的 `tb522fu-sidekeys`；旧版未按横竖屏反转 | 公开仓库的 `packages/y900-porting-services/usr/local/libexec/tb522fu-sidekeys` 已包含按横竖屏方向调用 `tb522fu-media-key volup-inverted`/`dms` 的逻辑；升级后先用 `pacman -Q y900-porting-services` 与 `pacman -Qkk y900-porting-services` 核对。不要手工用 scp 覆盖系统文件冒充安装；若你本地还有未合并的修正，请按仓库流程提交补丁，再通过 release/pacman 更新。 |
| 顶栏电量显示 N/A 或符号不对 | 旧 `get-power-usage` 只 glob `BAT*`，而 Y900 电池节点叫 `qcom-battmgr-bat`；`current_now` 的符号也未处理 | 已修复 `configs/y900/dms/plugins/powerUsagePlugin/get-power-usage`：遍历所有 `type=Battery` 的 power_supply 节点，优先 `power_now`，否则 `voltage_now*current_now` 并按符号输出。把该文件更新到 `~/.config/dms/plugins/powerUsagePlugin/` 后重启 DMS。 |
| `fish` 提示符不对 / kitty 启动 bash | 缺 fish 提示符主题及 kitty 默认 shell 配置 | 公开教程未安装 fish 提示符；如用 fish，安装 `fish-pure-prompt`（Arch 包名以仓库为准）并按 `pure_*` 变量配置；在 `~/.config/kitty/kitty.conf` 顶部以 `shell /usr/bin/fish` 指定 shell（或 `shell . /usr/bin/fish`，以 kitty 版本为准）。不装 fish 时保持默认即可。 |
| 蓝牙显示 `No default controller available` | 缺原厂 MAC 配置；`hci_qca` 未收到 `qca_bdaddr` | 仓库已有 `configs/y900/system/etc/modprobe.d/90-tb522fu-bluetooth.conf.example`：填自己设备的原厂地址（**不要复制别人设备 MAC**），权限 `root:root 0600`，安装为 `/etc/modprobe.d/90-tb522fu-bluetooth.conf`；重启或重新加载 `bluetooth`/`hci_uart` 后 `bluetoothctl show`。没有原厂地址时蓝牙可能需重新 setup 或无法出默认控制器。 |

## 5. 网络、更新与维护坑

| 问题 | 原因 | 仓库现状 / 处理 |
|---|---|---|
| 平板访问 GitHub 超时 | 直连速度慢或 TLS 中断 | 不是仓库脚本错误。可设置 `https_proxy=http://<host>:<port>`（只写你自己的代理地址，不要把私有 IP 写进仓库），或在工作站 `python3 -m http.server 8000` 提供 release 资产后再在平板用局域网地址取回。 |
| `self-update.sh` 的 API 403 或 TLS eof | GitHub API 匿名限额，或代理下 release CDN 不稳 | 已给 `flash/arch/board/self-update.sh` 增加 `Y900_UPDATE_API`（API base）与 `Y900_UPDATE_BASE`（release 下载 base）环境变量，无需改脚本。可把 release 资产放到主机 `dl/upstream-<tag>/`、本地 `python3 -m http.server 8000`，并让本地 API 返回等价的 releases JSON（`/api/tags/<tag>` 或 `/api?per_page=50`），再设这两个变量；用完后取消环境变量即可。仍优先用正常 GitHub/代理；403 时不要连续重试匿名 API。 |
| 内核更新后 A 槽没变 | `self-update.sh` 只写 `boot_b`（设计如此），不自动写 `boot_a` | `docs/REPRODUCE.md` 2.10 已注明只写 `boot_b`。如果你的启动链优先读 `boot_a` 且已确认 `boot_a` 不是原厂 Android 回退槽，更新成功后需由你手动镜像 `boot_b`→`boot_a` 并回读 SHA-256；**不要把原厂 Android 的 `boot_a` 覆盖掉**。仓库不默认自动写 A 槽。 |
| `pacman` 报 Landlock/sandbox | 内核未启用 Landlock 时 pacman 的 sandbox 选项会失败 | 在 `/etc/pacman.conf` 的 `[options]` 保留 `DisableSandbox`（或按发行版配置关闭 sandbox），并核对 `pacman --version`/内核 config；这是内核能力与 pacman 配置问题，不是包内容损坏。 |
| SSH 密码正确却 `permission denied` | `sudo` 连续失败触发 `pam_faillock`，账号被锁 10 分钟 | 停止重试；等锁定期结束，或在本地/串口用 `faillock --user <user> --reset`（需 root）后重试。不要把 `pam_faillock` 关掉来绕过。 |
| `ssh y900@...` 登录失败 | 实际用户名已被改成别的（例如现场用户改名）；文档里 `y900` 只是示例占位符 | 使用你自己的实际用户名；`REPRODUCE.md` 的用户名/`/home/<user>` 都是占位符，按实际替换。仓库不保存个人用户名。 |
| `ath12k fw stats done` 大约每 6 秒刷屏 | WCN7850 固件在 AP 信道切换后 stats 路径卡死，属固件/上游问题 | 不是本地配置错误；`docs/KNOWN-ISSUES.md` 记录 WoWLAN/s2idle 修复（`ath12k.wowlan_enable=0` 与内核补丁），该 stats 刷屏是另一个上游现象。可重载 `ath12k`、执行 suspend/resume 或重启；仅日志可用 `journalctl --vacuum-size=...` 回收空间，不能根治。 |
| USB 主机口插着电量仍下降 | 主机 USB 口通常只有 5V/100mA（约 0.5W），低于平板负载 | 正常现象，不是充电器/电池故障；需要充电时用原装或 PD 充电器，不要靠普通 USB 主机口维持电量。 |

## 6. 仍未解决或待验收（与现场反馈同步）

- 关机 10 秒级 `niri.service`/app autostart `TimeoutStopSec`：缓解 drop-in 尚未默认实施（见第 1 节）。
- Gaze 刷脸：HWKM 与 SSC handshake 已通；原现场的 aarch64 前端/PAM 未公开问题已补入公开 `packages/gaze-y900/`、`packages/gaze-y900-camera-gui/`、`packages/tb522fu-camera-isp/` 与预编译包（见 `docs/REPRODUCE.md` 2.9.1）；仍要求按 2.8 创建 UID 1001 的日常用户。
- 手写笔吸附充电与 `tb522fu_stylus` 读数：未实测。
- SD 卡热插、USB OTG/DP 外屏：未实测。
- s2idle 整晚续航、麦克风增益/多麦标定、s2idle 后音频：待验收。
- `PD_PPS` 超过 80% 的满电再协商：固件层根因未修，当前只保留手动旁路，实验自动旁路已移除；不要设置 80% 充电上限。
- `tb522fu-hexagonrpcd-resume`：模板已补，真实挂起/恢复仍需在带私有 SSC 组件的机器上验证。
- `dux-shell-touch` 与上游 2.2.2 的差异：由 Dux fork 的本地补丁保持，待上游 rebase；公开 `y900-porting` 不复制 Dux QML 源码。
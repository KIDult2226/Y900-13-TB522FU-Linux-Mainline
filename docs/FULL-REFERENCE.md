# 完整 rootfs 参考机包清单

`scripts/full/reference.py` 是独立 Python 3 工具。它只读取 pacman 的已安装/显式安装清单、启用同步源的包索引，以及 systemd 启用的服务单元名称；不读取 home、配置、日志或其他用户数据。采集文件默认写入 `$XDG_STATE_HOME/y900-porting/reference-inventory.json`（未设置时为 `~/.local/state/...`），新建的专用目录与文件权限分别为 `0700`、文件为 `0600`。文件仍可能暴露软件清单，请按私有数据保管；脚本不会上传任何内容。

## 参考机采集

在参考 Y900 上运行（只采集，不安装、不更新）：

```sh
python3 scripts/full/reference.py collect
# 或指定私有输出路径
python3 scripts/full/reference.py collect --output "$HOME/.local/state/y900-reference.json"
```

清单包含 `packages`（`pacman -Q`）、`explicit`（`pacman -Qqe`）、`current_source_matches`（当前源唯一同版本匹配）、`source_uncertain`（不确定项）、`sources`（按包索引的完整归属）与 `enabled_services`。源归属仅在当前启用同步源索引中找到**同版本且唯一**匹配时记为 `matched`；本地包、版本陈旧或多源歧义均标为 `uncertain`，不猜测来源。服务仅保留语法安全的 `.service` 单元名，实例单元（含 `@`）及其他单元类型会剔除。

## 离线对比

把参考 JSON 安全地带到构建主机后，将构建后 rootfs 中导出的 `pacman -Q` 文本（每行包名与版本）作为第二个输入：

```sh
python3 scripts/full/reference.py compare reference-inventory.json built-pacman-Q.txt
```

也可将第二个输入设为本工具的 JSON 清单。输出 JSON 报告 `missing`、`version_differences`、`extra`；“缺少”指参考机有、构建清单没有，“额外”反之。命令不需要联网或接触设备。

## 官方仓库候选（仅供维护者审阅）

```sh
python3 scripts/full/reference.py candidates reference-inventory.json \
  --output official-candidates.txt
```

输出为每行一个包名，只包含精确匹配 `core`、`extra`、`community`、`multilib` 或 `alarm` 的包；不确定来源和 `[dux-aarch64]` / `[dux-x86_64]` / `[y900-device]` / `[y900-local]` 包不进入列表。候选不是安装指令：脚本不会自动预装、生成安装命令或上传清单。维护者需按目标发行版与 rootfs 策略逐项审核。

## 验证

```sh
python3 -m unittest discover -s tests/full -p 'test_reference.py' -v
```

测试使用临时合成数据，不连接 Y900，也不运行 pacman/systemctl 采集命令。

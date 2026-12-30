# droidloom-superdrag

Prebuilt `droidloom-superdrag-1.0.0-20-any.pkg.tar.zst` is published in [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230) and matches the frozen Y900 board (`1.0.0-20`).

Y900 long-press text/image superdrag overlay for DroidLoom, built on the
workstation from `KIDult2226/droidloom` commit
`37cbcc7` (ancestor of `main` `8eb992e`; includes the superdrag capture series through `8eb6e0e03b`, the
clipboard UTF-8 fix `d09b0c21be`, and the v20 NeatTextView exact-capture fix). The
release archive is staged on the private `build-inputs` prerelease as
`droidloom-superdrag-overlay-1.0.0-20.tar.zst` and pinned by SHA-256 in the
PKGBUILD.

Current behavior (v20, on top of v13 touch 1 s / mouse 0.5 s holds and v14
cancel/shelf handling):

- v14: a super-drag that stays inside its source Android window is canceled
  instead of being treated as an internal drop/paste (no duplicate send); the
  presenter announces its external drag to the Dux transfer shelf with
  `dms ipc call transferShelf dragBegin` before `start_drag` and `dragEnd`
  when the drag finishes or is canceled.
- v18: framework `View` touch hook (`DroidloomSuperDrag`) registers app
  `TextView`/`ImageView` candidates with SystemUI's callback provider so exact
  text/image content is preferred; window screenshot crop/accessibility nodes
  remain the fallback. Image payloads are only original files when the exact
  callback succeeds; otherwise they are window screenshot crops.
- v17/v18: `SystemUI.apk` is packaged with `resources.arsc` stored and 4-byte
  aligned (required for the targetSdk 37 package scan); v18 restricts
  candidates to leaf text/image views and clears stale candidates across
  gestures.
- v20: framework `DroidloomSuperDrag` recognizes NeatTextView-style views
  (`getWrappedTextView().getText()`, falling back to `a()`) so WeChat
  `MMNeat7extView` bubbles capture the original unwrapped text: long URLs stay
  one complete line and explicit paragraph breaks stay newlines.
- v19: clipboard/drag path text normalizes percent-escaped UTF-8 `file://`
  URIs, absolute paths and file-only filenames; `ClipboardProvider` content URI
  path segments keep non-ASCII filename characters literal (encode only unsafe
  ASCII) so Chinese filenames do not surface as `%E4...` mojibake.

The package installs:

- `/usr/lib/droidloom/superdrag/SystemUI.apk` — superdrag accessibility service
  and callback provider, clipboard bridge/provider UTF-8 fixes, drag bridge;
- `/usr/lib/droidloom/superdrag/framework/services.jar` and `framework/oat/arm64`
  — `DroidloomTaskBackend` URI grants and drag dispatch, plus matching
  services dex/odex/vdex set;
- `/usr/lib/droidloom/superdrag/framework/framework.jar` and `framework/arm64`
  — framework `View` touch hook and matching boot images;
- `/usr/local/libexec/tb522fu-droidloom-wayland-<hash>` and
  `/usr/local/libexec/tb522fu-droidloom-window` — patched DroidLoom presenter
  and checksum-checking launcher;
- `/usr/local/libexec/droidloom-superdrag-analyze.py` — OCR/connected-component
  crop analyzer used by the presenter.

Pacman install/upgrade hooks make `/var/lib/droidloom/users/*/data/data/local/tmp/droidloom-clipboard`
world-writable and point the relevant `/etc/droidloom/cell.json`
`android_file_overrides` entries at the packaged files. Removal restores the
default `/usr/lib/droidloom/current/...` sources.

Verified on Y900 with `droidloom-superdrag 1.0.0-12`: WeChat image → QQ and
QQ image → WeChat image drops, plus WeChat text → QQ and QQ text → WeChat
paste. `1.0.0-13` added the 1 s touch / 0.5 s mouse hold thresholds (verified
on Y900). `1.0.0-14` was verified on Y900: releasing a QQ/WeChat super-drag
inside its source window cancels without duplicate send, the transfer shelf
shows its edge peek while the ghost is held and stores a dropped image, and
QQ text → WeChat input cross-app paste still works.

`1.0.0-19` was verified on Y900: a Chinese file copied from DMS via DroidLoom
clipboard sync and pasted through WeChat's long-press paste menu shows the raw
UTF-8 path `/tmp/clipboard-zh-test/中文测试_文档2026.txt`
without percent-escaped Chinese; WeChat inserts this as a text path (no
attachment upload UI for this ClipData). v18 superdrag image exact regression
also passed: `captured ... 1902x2232 exact=image`.

`1.0.0-20` was verified on Y900: WeChat `MMNeat7extView` bubbles reported
`captured ... exact=text`; a wrapped long URL was stored as one complete
88-byte line with no inserted spaces/newlines, and an explicit
`PARA2\nPARA3` bubble kept its newline.

Restart DroidLoom (`droidloomctl restart` or reboot) after install/upgrade.
Because the package overrides `framework.jar`/`services.jar`/oat and
`SystemUI.apk`, re-verify after any `droidloom-runtime`/`droidloom-image`
upgrade and bump/rebase this package for the new image.

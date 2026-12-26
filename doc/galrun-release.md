# GalRun Web 引擎发布

新机器从自有 fork 克隆 `galrun` 分支，带上子模块，执行 `git fetch origin --tags`。从私有备份取上一版含 engine.json 的完整目录，作为回滚点和 JSZip 3.10.1 来源。按 CLAUDE.md 安装构建工具，另需 Node、C++17、Python Playwright 和 Chromium。激活 emsdk 6.0.9，VCPKG_ROOT 指向脚本固定的 vcpkg 提交。

```bash
git switch galrun
git pull --ff-only origin galrun
git submodule update --init --recursive
git push origin galrun
python3 scripts/galrun_release.py "$VERSION" --previous "$PREVIOUS_DIR" \
  --note "$FIX" --targets "$SCOPE" --test-only
```

版本号格式为 YYYYMMDD-name。填写本次修复、目标处理机或作品编号及原版本。正式归档去掉 --test-only。脚本在隔离目录检出提交并重建，使用提交时间、固定源码路径映射和统一资源时间。检查通过后把文件和 engine.json 放入 ~/work/kr2-releases/版本号，再推送带清单摘要的标签。新版本保留原目录。推送中断时核实本地标签、远端和清单后仅补推缺失标签，不覆盖同名标签。

在 GalRun 管理仓用 tools/krkr_web/deploy_processor.sh check 和 apply 指向归档目录。它核对远端标签、提交、清单与文件。归档命令不会改动在线游戏。更新各作品时单独保存旧入口、做对应场景验证并记录生效范围。生产回退用部署备份。引擎更新后从干净源码重建，勿在旧 out 下手工替换 WASM。

## Web BPG 解码

首次配置时，CMake 从 Bellard 的站点下载 libbpg 0.9.8 源码并校验 SHA-256。Web 只编译静态图片解码所需的代码，动画取首帧。BPG 的 HEVC 数据使用专用的 SPS 格式，不能与音视频的 FFmpeg 共用解码器。两者的内部符号用 `platforms/web/bpg/private_symbols.h` 隔离。升级依赖时，核对 `llvm-nm --extern-only --defined-only libkrkr2_web_bpg.a`，公开名称应只有 `bpg_decoder_*` 和 `krbpg_*`，更新随包许可证。

在仓库根目录运行 `python3 tests/web/check_bpg.py` 可单独复测 Web Release 产物。该测试使用依赖自带的两张样图，在 Chromium 内通过 Bitmap 检查文件头、伪装成 PNG 和 TLG 的 BPG、透明通道、独立遮罩和损坏数据。发布脚本自动执行此测试。

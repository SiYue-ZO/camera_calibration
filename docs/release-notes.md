海康 MV-CS016-10UC 相机内参标定工具，包含海康采图接口、离线标定、实时去畸变预览、配置及可打印 A4 圆点板。

下载与你的系统匹配的 `ubuntu-22.04-x86_64` 或 `ubuntu-24.04-x86_64` 压缩包及对应 `.sha256` 文件。当前二进制不支持 Windows、ARM64 或其他 Ubuntu 版本。

```bash
sha256sum --check camera-calibration-*.tar.gz.sha256
tar -xzf camera-calibration-<版本>-ubuntu-<系统版本>-x86_64.tar.gz
cd camera-calibration-<版本>-ubuntu-<系统版本>-x86_64
./install-dependencies.sh
# 另行安装完整海康 MVS SDK，通常位于 /opt/MVS
./hik_calibration --version
./hik_calibration list
./hik_calibration capture --input=data/session01
./hik_calibration calibrate --input=data/session01 --output=results/session01.yaml
```

无需本地编译。压缩包使用系统 OpenCV 运行库，未捆绑海康 SDK；请安装完整官方 MVS Linux SDK（包含 USB 传输库与权限规则），并关闭占用相机的 MVS Viewer。SDK 位于其他位置时，使用 `HIK_SDK_ROOT=/你的/MVS ./hik_calibration list`。

包内 `build-info.json` 记录版本、源码提交、平台、依赖和程序校验值。启动脚本保留当前工作目录，建议在解压后的目录中执行命令。

已在对应 Ubuntu 平台通过构建、模拟标定和解压包测试；真实相机取图及标定效果待真机测试。请阅读包内 `docs/hardware-testing.md`。A4 PDF 按横向、100% 实际尺寸打印，圆心间距 25 mm、圆直径 12 mm。

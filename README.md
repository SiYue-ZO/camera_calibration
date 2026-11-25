# 海康 MV-CS016-10UC 独立相机内参标定

使用与 sp_vision_25 一样的 **10 列 × 7 行对称圆点阵列**和 OpenCV `calibrateCamera`。仅依赖 OpenCV、海康 MVS SDK；不需要 IMU、CAN、ROS、OpenVINO、fmt 或 yaml-cpp。这是相机内参标定工具；相机到云台的手眼标定需要额外姿态数据，不在本工具范围内。

**当前状态：离线测试通过，真机标定待测试。** 参见 [验证记录](docs/validation.md)、[真机测试步骤](docs/hardware-testing.md) 和 [测试记录模板](docs/hardware-test-record-template.md)。

## 下载二进制直接使用

从 [GitHub Releases](https://github.com/SiYue-ZO/camera_calibration/releases) 下载匹配系统的 `ubuntu-22.04-x86_64` 或 `ubuntu-24.04-x86_64` 包及 `.sha256` 文件。私有仓库下载需要登录有权限的账号；也可通过 GitHub CLI 下载，例如：

```bash
gh release download --repo SiYue-ZO/camera_calibration \
  --pattern '*ubuntu-24.04-x86_64.tar.gz*'
sha256sum --check *.tar.gz.sha256
tar -xzf camera-calibration-v0.1.0-ubuntu-24.04-x86_64.tar.gz
cd camera-calibration-v0.1.0-ubuntu-24.04-x86_64
./install-dependencies.sh
```

示例版本号随 Release 更新；Ubuntu 22.04 用户选择对应包。目前不提供 ARM64 或 Windows 二进制。

安装完整官方海康 MVS SDK 后，无需 CMake 或编译器即可使用：

```bash
./hik_calibration --version
./hik_calibration list
./hik_calibration capture --input=data/session01
./hik_calibration calibrate --input=data/session01 --output=results/session01.yaml
./hik_calibration preview --output=results/session01.yaml
```

包内含默认配置、A4 图案、生成器和说明；`install-dependencies.sh` 安装与构建平台匹配的 OpenCV 运行库。海康 SDK 不包含在包内，需安装其 USB 传输库和设备权限规则。SDK 不在 `/opt/MVS` 时，使用 `HIK_SDK_ROOT=/your/MVS ./hik_calibration list`；也支持现有 `LD_LIBRARY_PATH`。建议从解压目录执行，数据和结果路径相对于当前工作目录。

下文 `./build/hik_calibration` 是源码编译后的路径；使用下载包时替换为 `./hik_calibration`。

## 获取项目与目录

```bash
git clone https://github.com/SiYue-ZO/camera_calibration.git
cd camera_calibration
```

这是私有仓库，需要使用有访问权限的 GitHub 账号。

```text
camera_calibration/
├── src/                    # C++ 海康采图与 OpenCV 标定
├── tests/                  # 模拟成像和离线流程测试
├── packaging/              # 下载包启动器和系统依赖安装脚本
├── scripts/                # 二进制打包工具
├── boards/                 # 已生成的 A4 PDF / SVG / PNG 和尺寸数据
├── docs/                   # 验证状态、真机步骤、测试记录模板
├── .github/workflows/      # 离线测试、双平台构建及 Release 发布
├── CMakeLists.txt
├── config.json             # 共用的相机与圆点板配置
└── generate_board.py        # 仅依赖 Python 标准库的标定板生成器
```

构建目录、SDK、采集照片 `data/`、标定结果 `results/` 不纳入版本管理。

## 自动构建与发布

- 推送 `main` 或手动运行 **Build binaries and publish release** 工作流：构建 Ubuntu 22.04/24.04 x86_64 包，通过测试后上传到 Actions Artifacts，保留 14 天。
- 推送 `v*` 版本标签：在上述两个平台测试实际解压包后，自动创建 GitHub Release，附带两个完整功能包及 SHA256 校验文件。
- CI 固定参考项目提交和 SDK 主库 SHA256，仅用于编译链接及离线测试；下载包不包含厂商 SDK。对应来源写入 `build-info.json`。

维护者发布新版本示例（先更新源码版本及必要说明，再提交）：

```bash
git tag -a v0.1.1 -m "Release v0.1.1"
git push origin v0.1.1
```

两个平台构建或测试失败时，不会创建 Release；已有版本不会自动覆盖。自动测试不连接真实相机，真机验证状态单独记录。

## 1. 生成并打印 A4 标定板

```bash
python3 generate_board.py
```

生成程序仅用 Python 标准库，无需 pip 安装。默认输出到 `boards/`：

- `a4_circles_10x7.pdf`：推荐用于打印，矢量图，精确 A4 横向尺寸。
- `a4_circles_10x7.svg`：毫米尺寸矢量图。
- `a4_circles_10x7.png`：300 DPI 栅格图，带物理分辨率元数据；无文字标注。
- `a4_circles_10x7.json`：圆心坐标及实际尺寸。

默认相邻圆心间距 **25 mm**，黑圆直径 **12 mm**；完整阵列外接尺寸 237 × 162 mm，适合 297 × 210 mm 横向 A4。原项目的 40 mm 间距无法放在一张 A4 上。全部工具共用 `config.json`，修改板子参数后须重新生成、打印和采集。

**打印设置：A4、横向、实际大小 / 100%，关闭“适合页面”“缩小超大页面”等缩放。** 用尺子量底部标尺两端刻线间距，应为 100 mm；也可量第一列到最后一列圆心，应为 225 mm。打印失真、横纵缩放不同应重新打印。将纸张平整贴在硬板上，避免卷曲、褶皱、反光。不要只在屏幕上展示该图案完成正式标定。

```bash
# 可选：更改 PNG 分辨率或输出位置，PDF/SVG 尺寸不受 DPI 影响
python3 generate_board.py --config=config.json --output-dir=boards --dpi=600
```

## 2. 安装依赖和编译

Ubuntu：

```bash
sudo apt install build-essential cmake libopencv-dev python3
```

安装海康官方 **完整 Linux MVS SDK**（通常位于 `/opt/MVS`）。SDK 的 USB 传输库、像素转换库、设备权限规则也必须安装，单独一个 `libMvCameraControl.so` 不能替代完整运行环境。确认 MVS Viewer 能打开相机，然后关闭 Viewer 释放相机。

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DHIK_SDK_ROOT=/opt/MVS
cmake --build build -j4
```

CMake 自动选择 x86_64 的 `lib/64` 或 ARM64 的 `lib/aarch64` 等目录。非标准 SDK 布局可以显式指定：

```bash
cmake -S . -B build \
  -DHIK_INCLUDE_DIR=/your/sdk/include \
  -DHIK_LIBRARY=/your/sdk/lib/libMvCameraControl.so
```

没有相机/SDK 时，可独立编译离线标定功能：

```bash
cmake -S . -B build-offline -DHIK_ENABLE_CAMERA=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-offline -j4
```

## 3. 配置和采图

所有命令均在本目录执行，OpenCV 命令行参数使用 **`--名称=值`** 格式。

```bash
./build/hik_calibration list
./build/hik_calibration capture --config=config.json --input=data/session01
```

采图窗口按 `s` 保存、`q`/Esc 退出。仅在完整圆点阵列检测成功时保存。窗口可缩放显示，保存的是未绘制标记、未缩放的原始分辨率无损 PNG。输出目录必须为空，可重新指定 `data/session02`；避免覆盖或混入其他相机的数据。采集目录附带相机序列号、曝光、板子尺寸等元数据。

多相机情况下，在 `config.json` 设置 `camera_serial`（优先），或显式指定枚举索引：

```bash
./build/hik_calibration capture --input=data/session01 --device=0
```

`config.json` 中 `exposure_ms` 单位为毫秒，`gain_db` 为 dB，`frame_rate` 为目标帧率。默认关闭自动曝光、自动增益、触发模式和图像翻转，使用全分辨率、零偏移、无 binning/decimation；默认曝光 3 ms、增益 10 dB、帧率 30 FPS。参数必须落在实际相机支持范围。采图不需要 vid/pid，也不会重置 USB 设备。

建议采集 **20～30 张以上**清晰且姿态多样的照片：

1. 固定镜头焦距和对焦；镜头、相机应使用正式运行时的安装状态。
2. 让板子依次出现在画面中心、上下左右和四角，覆盖不同大小的区域。
3. 改变距离，并绕水平轴和竖直轴适度倾斜；不要全部正对相机或只是平移。
4. 每次保持完整圆点阵列入镜，圆点清晰可分辨，板子静止后按 `s`。
5. A4 板适合在圆点能充分分辨的距离采图，不必照搬实际自瞄距离；切勿为拍板子重新对焦后又在正式使用时改变焦点。

相机与板子的哪一方移动均可。若显示 `NOT FOUND`，检查黑圆白底、完整阵列、曝光、清晰度、板子尺寸配置和倾斜程度。

## 4. 内参标定和结果

```bash
./build/hik_calibration calibrate \
  --config=config.json --input=data/session01 --output=results/session01.yaml
```

默认不打开窗口，支持无桌面的离线标定；加 `--show` 可逐张检查识别结果，按任意键继续、`q` 取消。输入目录中的 PNG/JPG/BMP/TIFF/PGM 均可读取，允许编号不连续。未识别的照片跳过；有效照片尺寸不一致则报错；目录中有 `capture.json` 时，会检查采图时与标定时的板子参数是否一致。默认至少需要 12 张有效照片，不自动删除高误差视图。

结果包含：

```yaml
image_width: ...
image_height: ...
camera_matrix: [fx, 0, cx, 0, fy, cy, 0, 0, 1]
distort_coeffs: [k1, k2, p1, p2, k3]
rms_reprojection_error_px: ...
mean_reprojection_error_px: ...
```

实际文件还包含板子尺寸、有效图数、每张图的 RMS 和板子到相机的位姿。`camera_matrix` 按行展开，焦距/主点单位为像素；畸变系数无量纲；每张图的 `tvec_mm` 单位为毫米。

默认 `fix_k3: true`，与原项目一致，固定 `k3=0`。较大视场角镜头可设为 false，重新标定比较，并用独立照片验证。使用普通针孔相机畸变模型，不适用于鱼眼镜头。

程序同时报告 OpenCV 的 **RMS 重投影误差**及原项目使用的 **点距离平均误差**，两个数字定义不同。RMS 约低于 0.5 px 可作为初步参考，仍需检查视野覆盖、各视图误差、主点/焦距合理性以及独立照片/已知尺寸目标上的效果。不能仅凭低误差判定精度。高误差照片可人工检查并移出数据目录，补拍后使用新的输出文件重新标定。已有结果不会被覆盖。

同时生成 `results/session01_undistorted.png`，使用第一张有效照片预览去畸变效果，不裁剪、不缩放。

将结果中的 **`camera_matrix` 和 `distort_coeffs` 两个字段**复制到原项目实际运行的配置文件（如 `configs/standard3.yaml`）；若还要做原项目的手眼标定，也填入原项目的 `configs/calibration.yaml`。本程序不会生成 `R_camera2gimbal` / `t_camera2gimbal`。

正式运行分辨率、ROI、缩放、翻转、焦距/对焦应与标定一致；否则需要正确变换内参或重新标定。原项目的 PnP 已使用畸变系数，不要再把已去畸变的图像配同一份非零畸变系数重复处理。

## 5. 真机去畸变预览

```bash
./build/hik_calibration preview --config=config.json --output=results/session01.yaml
```

左侧原图、右侧去畸变图。相机分辨率必须与标定记录一致。观察画面边缘直线的弯曲是否改善，按 `q`/Esc 退出。更充分的验证应使用未参与拟合的新照片或已知尺寸目标。

## 6. 测试和常见问题

```bash
ctest --test-dir build --output-on-failure
```

测试无需相机：检查 A4 尺寸、默认/自定义板子检测、模拟多姿态成像的内参恢复，以及空目录、数据不足和分辨率混用等错误处理。真实相机采图仍需硬件验证。

- `MVS SDK not found`：设置 SDK 路径，或选择离线编译。
- 枚举不到设备：先检查完整 MVS USB 传输库、SDK 的设备权限规则、USB 连接和 MVS Viewer；仅仓库附带的主链接库不保证可枚举相机。
- 打不开相机：关闭其他相机程序，确认设备权限和序列号。
- 设置参数报错：对照 MVS Viewer 中的相机可用参数及范围修改配置。
- 无图像超时：检查 USB3 连接、供电、占用情况；连续 5 次超时后程序报错退出。
- 采图和预览需要桌面显示环境；离线标定默认无需 GUI。

代码中的 SDK 接口与圆点标定流程参考了 [TongjiSuperPower/sp_vision_25](https://github.com/TongjiSuperPower/sp_vision_25)。本程序运行时依赖 OpenCV 和用户安装的 MVS SDK；本仓库不分发厂商二进制，也不需要相邻的原项目目录。

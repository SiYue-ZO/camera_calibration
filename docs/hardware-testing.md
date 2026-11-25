# 真机标定测试

适用设备：海康 MV-CS016-10UC。当前阶段为**离线测试通过，真机测试待完成**。不要将模拟数据的误差写成真实相机精度。

## 1. 准备环境

在仓库根目录操作。安装完整海康 MVS Linux SDK，连接 USB3 相机，先用 MVS Viewer 确认能够正常取图，再关闭 Viewer。

**使用 Release 下载包：**按 README 安装匹配平台的系统依赖与完整 MVS SDK，跳过下面的编译命令；后文所有 `./build-mvs/hik_calibration` 改为解压目录中的 `./hik_calibration`。运行 `./hik_calibration --version`，并在测试记录中保存包内 `build-info.json`。

如果当前电脑之前使用过原项目附带的链接库做编译检查，请使用新的 `build-mvs` 目录配置，避免旧 CMake 缓存继续指向该库：

```bash
cmake -S . -B build-mvs -DCMAKE_BUILD_TYPE=Release \
  -DHIK_SDK_ROOT=/opt/MVS -DBUILD_TESTING=ON
cmake --build build-mvs -j4
ctest --test-dir build-mvs --output-on-failure
./build-mvs/hik_calibration list
```

枚举成功后，将设备序列号填写到 `config.json` 的 `camera_serial`。若有多台相机，必须确认选择正确的设备。

出现 `0x80000006` 或枚举失败时，先确认完整 SDK 的 USB 传输库（如 `libMvUsb3vTL.so`）及设备权限规则是否安装，使用 MVS Viewer 交叉检查；错误码本身不能唯一确定原因。

## 2. 打印与检查

使用 [A4 PDF](../boards/a4_circles_10x7.pdf)，横向 A4、实际大小 100%，关闭适应页面。

- 用尺子核对标尺两端刻线间距为 100 mm。
- 核对横向第一列到最后一列圆心间距为 225 mm、纵向第一行到最后一行圆心间距为 150 mm。
- 黑圆直径为 12 mm，阵列为 10 列 × 7 行。
- 纸张固定于平整硬板，不弯曲、不反光。
- 固定镜头焦距和对焦，标定及后续正式使用期间不改变。

## 3. 采集与标定

将下面的日期和批次替换为本次测试标识；每次采图使用一个新的空目录。

```bash
mkdir -p results
./build-mvs/hik_calibration capture \
  --config=config.json --input=data/YYYYMMDD_session01
```

采集 20～30 张以上不同位置、距离、倾角的清晰照片，覆盖中心和四角。每次待标定板静止后按 `s`；`q` 退出。

```bash
./build-mvs/hik_calibration calibrate \
  --config=config.json --input=data/YYYYMMDD_session01 \
  --output=results/YYYYMMDD_session01.yaml --show

./build-mvs/hik_calibration preview \
  --config=config.json --output=results/YYYYMMDD_session01.yaml
```

检查每张图的圆心检测、总体及每张图的重投影误差、焦距/主点、去畸变后边缘直线。高误差视图先人工查明原因，补拍后另存一份标定结果，避免只靠删除数据降低误差。

使用另一批未参加拟合的照片或已知尺寸物体验证效果。更换镜头、对焦、分辨率或图像几何变换后，需要重新确认内参适用性。若后续在 sp_vision_25 中测试，使用同样的图像模式，并填入结果的 `camera_matrix` 和 `distort_coeffs`。

## 4. 留存测试记录

将 [记录模板](hardware-test-record-template.md) 复制为 `results/YYYYMMDD_test-record.md` 后填写。`data/` 和 `results/` 默认不会进入 Git，原始照片及结果应自行备份；确定要分享的结果可单独整理后提交。

建议一并保存：

- `git rev-parse HEAD` 输出的版本号、系统和 MVS SDK 版本。
- 本次 `config.json` 副本、`capture.json`、`images.csv` 和原始 PNG。
- 标定 YAML、去畸变图片、运行日志和独立验证结果。
- 采集时的镜头、分辨率、打印尺寸检查结果。

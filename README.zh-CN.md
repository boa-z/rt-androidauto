# rt-androidauto

面向 RTOS 和嵌入式系统的可移植 Android Auto Receiver SDK。

[English](README.md)

## 安装 Linux SDK

```sh
cmake -S . -B build/sdk -DRTAA_TESTS=OFF -DRTAA_MBEDTLS_SOURCE=/path/to/mbedtls-2.28 -DCMAKE_INSTALL_PREFIX="$PWD/prefix"
cmake --build build/sdk --target install -j4
cmake -S examples/installed -B build/consumer -DCMAKE_PREFIX_PATH="$PWD/prefix"
cmake --build build/consumer
```

[独立应用示例](examples/installed) 只使用公开头文件。Make 工程可把 `prefix/lib/pkgconfig` 加入 `PKG_CONFIG_PATH`，使用 `pkg-config --cflags --libs rtandroidauto` 获取参数。源码集成可在 `add_subdirectory` 后链接 `rtandroidauto::core`。作为子工程时测试和安装默认关闭。双协议部署先把 rtcarplay 安装到同一前缀，再把 `-DRTAA_MBEDTLS_SOURCE=...` 换成 `-DRTAA_CARPLAY_TLS=ON`，共享 TLS 实现。未指定这两个选项时使用系统 Mbed TLS 2.28。

当前交付是可独立构建、经过 Host 测试的首版 SDK，包含 C11 的 AOA 控制请求、AAP 流解析和按通道分片重组、mbedTLS TLS 1.2 后端、nanopb 服务发现、基础 H.264/PCM/麦克风会话、输入和基础传感器。协议核心不依赖 RT-Thread、D213、MPP、CherryUSB、LVGL 或 rt-carplay。可选 RT-Thread Port 提供分配器和单调时钟。

SDK 已实现有界重连、协商按键、按键重复与长按，以及最多五个并发触点。Linux evdev 和 RT-Thread 面板按驱动上报的点数接入，共用 Mobility Cockpit UI。Host 测试覆盖五指按下、移动、中间触点抬起和取消。D213 Linux 与 Luban-Lite 固件均包含实验性 USB AOA 接收器，手机手势与面板精度待实测。无线协议核心支持 RFCOMM 启动和可选的 WPP 6.0 版本探测，完整蓝牙配对、Wi-Fi 自动连接和跨协议切换仍待集成。[多点触控依据与生命周期](docs/connection-lifecycle.md) · [无线协议范围](docs/wireless.md)

## 构建与验证

准备 CMake 3.20+、C11 编译器和本地 mbedTLS 2.28.9 源码目录。构建过程不会联网下载依赖。

```sh
cmake -S . -B build -DRTAA_MBEDTLS_SOURCE=/path/to/mbedtls-2.28.9 -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j4
ctest --test-dir build --output-on-failure
```

Linux 可追加 `-DRTAA_SANITIZERS=ON`。Windows Visual Studio 生成器需要为构建和测试分别追加 `--config Debug` 和 `-C Debug`。本地 Windows 使用 MinGW/Ninja 验证。

nanopb 运行库和生成的消息源码已随 SDK 提供。重新生成和核对协议定义时使用 `requirements-dev.txt`、`scripts/generate-proto.py` 和 `scripts/verify-protocol.py`。

平台必须提供真实的传输、音视频 sink、麦克风控制、随机数和凭证信任策略。服务 Channel ID 来自实际注册和服务发现描述，不能将角色枚举值当作固定通道号。所有 Receiver API 由一个工作线程串行调用；回调不得重入同一个对象。

`include/rtaa/connection.h` 提供有界重连：只对传输 I/O 错误和超时重试，达到次数上限后等待显式重新启动。输入绑定、手势与取消规则见 [连接和输入生命周期](docs/connection-lifecycle.md)。

具体实现范围、验证结果、剩余工作和整机集成前置条件见 [交付状态](docs/delivery-status.md)、[协议兼容性](docs/protocol-compatibility.md)、[移植说明](docs/porting.md) 和 [Luban-Lite 集成准备](docs/luban-lite-integration.md)。

组合 SDK 使用 GPL-3.0-only，保留 nanopb、Open Android Auto 和 AllPlay 的原始声明，详见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

有线协议扩展进展：已新增导航焦点、语音/电池通知、通话可用状态发送、
通道关闭与重开、发送分片、可配置按键/旋钮及传感器调度回调。详见
[扩展实现与待办](docs/wired-extensions.md)。默认仍采用 AAP 1.1；可配置
版本上限不代表完整实现对应版本。无线和真实手机验证仍未完成。

媒体信息扩展：可选动态通道已支持播放状态及曲目标题、歌手、专辑文本，
保留可选字段并在通道关闭时清理应用缓存；封面图、媒体浏览及仪表交互尚未实现。
详见 [媒体信息接口与边界](docs/media-information.md)。

导航/电话状态扩展：已加入语义导航服务发现、显式启动/停止、状态、转向、
车道、目的地、距离/ETA，以及电话状态接收和仪表输入发送接口。可选字段
与 64 位时间保留原值，通道退役清理缓存。详见
[接口、静态边界与未实现项](docs/navigation-phone.md)。

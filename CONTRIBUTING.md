# Contributing / 参与贡献

Keep each PR focused on the portable SDK. Include a regression test for fixes. Follow the [build and test guide](README.md#build-and-test) and report host and device results separately. Use [private reporting](SECURITY.md) for vulnerabilities.

每个 PR 聚焦一项跨平台 SDK 变更。修复缺陷时请添加回归测试，按[构建与测试说明](README.zh-CN.md)验证，分别列出主机和真机结果。漏洞请[私下报告](SECURITY.md)。

Document public APIs in `include/rtaa/` with Doxygen. Specify ownership, callback lifetime, threading and errors where relevant. Run `mkdir -p build && doxygen Doxyfile` and review `build/doxygen/html/index.html`. Update both language guides when behavior changes.

在 `include/rtaa/` 公开头文件中用 Doxygen 说明适用的所有权、回调生命周期、线程约束和错误语义。运行 `doxygen Doxyfile` 并检查生成的 HTML。行为变化时同步更新中英文指南。

## SDK releases / SDK 发布

Version this SDK independently of the demo, firmware and protocol. During `0.x`, API and ABI stability across versions is not guaranteed. Document breaking changes and rebuild consumers.

SDK 独立于演示应用、固件和协议版本。`0.x` 不承诺跨版本 API/ABI 兼容。记录破坏性变更并重新编译消费者。

Before tagging `v0.MINOR.PATCH`, match the CMake project version, run host tests and Doxygen, and build the [installed SDK example](README.md#install-the-linux-sdk) against a clean prefix. List tested targets and known limitations.

打标签前核对 CMake 项目版本，运行主机测试和 Doxygen，在全新安装目录验证[独立 SDK 示例](README.zh-CN.md)。发布说明列出已测平台和已知限制。

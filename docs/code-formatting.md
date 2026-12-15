# C/C++ formatting and API documentation / 代码格式与接口文档

Use the same local `.clang-format` as `rt-carplay`, derived from [RT-Thread](https://github.com/RT-Thread/rt-thread/blob/7c974b59fdc258afbdb19c378f250bcd95511537/.clang-format). No sibling checkout is needed to build or check the SDK. Format handwritten sources only, not generated protobuf or third-party code.

两套 SDK 使用相同的本地配置，不要求同时检出。四空格缩进，保留头文件顺序，不自动添加花括号。只处理手写代码，排除生成代码及第三方实现。

```sh
python -m pip install -r requirements-dev.txt
python scripts/check-format.py --fix
python scripts/check-format.py
python scripts/check-api-docs.py
mkdir -p build
doxygen Doxyfile
```

To compare configurations in a combined checkout, run `python scripts/check-format.py --reference ../rt-carplay/.clang-format`. Add `--fix` to import the reference and reformat. Check the output with `git diff --check`.

合并检出时可用 `--reference` 比较配置，搭配 `--fix` 同步并格式化。检查 `build/doxygen/html/index.html`；覆盖率只统计公开函数和回调类型，不能替代语义审查。

Write English Doxygen directly above each public declaration. Include `@file`, a short description and, where relevant, `@param`, `@return`, ownership, pointer lifetime, units, error conditions and callback serialization. Do not document private implementation details as public contracts.

公开声明前使用英文 Doxygen，说明参数、返回值、所有权、指针有效期、单位、错误及回调线程限制。不要将内部实现细节写成公开契约。

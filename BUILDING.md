# 开发与打包

安装 Release 无需编译。v1.0 的原生 DLL 与用户验证过的 v0.2.2 完全相同；仅调整发布版本标识。

## 构建原生模块

需要 Windows x64、Python 3.11+、Visual Studio C++ 工具链、clang-cl 或 clang，以及已配置、构建好的匹配 UE4SS SDK。

设置 `UE4SS_SDK_ROOT` 指向 SDK。参考源码为 [RE-UE4SS 063a61c](https://github.com/Huarch/RE-UE4SS/commit/063a61c2f7131f5412cb87f652c788b05de52cc4)；构建脚本读取 SDK 的 `b/cppmods/KismetDebuggerMod/KismetDebuggerMod.vcxproj`，并链接 `b/Game__Shipping__Win64/lib/UE4SS.lib`。脚本自行编译仓库内的 MinHook。

```powershell
python build_native.py
python verify_scene_lua.py
```

Lua 检查还需要 `requirements-dev.txt` 中的依赖。原生检查使用私有模拟对象，Lua 检查使用模拟 UE4SS 环境，均不证明真实游戏或 VR 的运行效果。

## 打包

```powershell
python package_scene.py
python package_with_ue4ss.py
```

输出位于 `dist`。打包程序只收录指定文件，并逐项验证清单和 ZIP 哈希。运行时数据、诊断快照和开发构建产物不进入发布包。

`verify_release_installers.py` 在隔离目录验证安装及运行库集成，不操作游戏进程。

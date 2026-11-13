# 开发与打包

## 原生构建

Windows x64、Python、Visual Studio C++ 工具链、clang-cl 和已构建的 UE4SS SDK。
设置 `UE4SS_SDK_ROOT` 指向 SDK；需要其中的生成头文件、KismetDebuggerMod.vcxproj、UE4SS.lib 和 fmt.lib。

```powershell
python build_native.py
python verify_scene_lua.py
python verify_native_imports.py
```

Lua 检查需要 `requirements-dev.txt`。模拟检查与导入检查不等于游戏内验证。

## 当前发布包

```powershell
python package_drop_in.py
```

输出 `dist/FDExperimentAnywhere-Playtest-v1.0.7-with-UE4SS-drop-in.zip`。
只收录当前 Mod、UE4SS 必需文件及安装说明；以文件清单和字节比较检查包内容。
旧 `package_scene.py`、`package_with_ue4ss.py` 和安装脚本保留作历史参考，不用于当前发布。

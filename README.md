# Fallen Doll Experiment Anywhere · v1.0

Playtest 独立 Mod，安装后默认开启，无快捷键。

- 放宽实验的场景、靠墙和设施放置限制。
- 去掉受场景限制卡片的灰色遮罩与锁图标，保留适用场景图标、条件文字和预览提示。
- 卡片复用、切换场景时恢复原显示状态。

**不解锁尚未拥有的实验。** 本 Mod 不修改购买、所有权或云端解锁数据。

## 安装

从 [v1.0 Release](https://github.com/Huarch/FallenDoll-ExperimentAnywhere/releases/tag/v1.0) 下载完整包 `FDExperimentAnywhere-Playtest-v1.0-with-UE4SS.zip`，解压后执行：

```powershell
.\Install-UE4SS.ps1
.\Install-ExperimentAnywhere.ps1
```

已有兼容 UE4SS 可下载仅 Mod 包并执行第二步。自定义游戏目录时，两条命令均添加 `-GameRoot '游戏根目录'`。安装程序保留已有 UE4SS 设置和其他 Mod；需要更新运行库时先手动关闭游戏，安装后手动启动。

只更新 Mod 时可使用 `-StageForNextLaunch`，下次手动重启生效。

## 卸载

手动关闭游戏后执行 `Uninstall-ExperimentAnywhere.ps1`。只移除此 Mod，保留共享 UE4SS 和其他 Mod；备份在游戏目录的 `FDExperimentAnywhere-backups`。

## 支持范围

仅支持经过校验的 Playtest 主程序、脚本包和 UE4SS，版本不符时停止启用。已通过用户桌面实测；VR 和全部姿势未逐项验证。不生成缺失的固定设施，相关姿势可能悬空或穿模。不适用于 Demo 或 Legacy。

开发构建见 [BUILDING.md](BUILDING.md)，第三方许可见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

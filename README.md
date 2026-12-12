# Rewrite Quest 中文修改器

适用于 Steam 版《Rewrite Harvest festa!》的 Rewrite Quest 模式。插件为 Windows 32 位 x86 ASI，面板使用中文。

| 功能 | 操作 |
| --- | --- |
| 数值与队伍 | 调整欧若拉点数、等级、HP、MP 和基础属性，支持当前队伍补满 |
| 道具库 | 按名字、ID 或分类搜索。已有中文汉化时优先使用汉化道具名称表 |
| 自动托管 | F9 启停。迷宫寻路、拾取、普攻和结算。剧情对白由玩家推进 |
| 全收集 | 从独立副本应用道具、工房配方、地图、拾取标志和已识别的全局收藏 |
| 未读剧情 | 读取本机存档的已读标志。标为可播放的入口可从副本活动室调用游戏原生脚本 |

## 安装

1. 使用 Steam 的「浏览本地文件」打开游戏目录。支持 Windows Steam 英文版 Build **19215585**。启动时会校验对应的游戏 EXE 与场景包。
2. 准备 [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases) x86。已安装兼容的 ASI Loader 时沿用现有文件。首次安装可参考 Loader 自带说明，将其 x86 代理作为游戏根目录的 `winmm.dll`。已有同名 DLL 时先保留原文件。
3. 从本仓库的 Releases 下载 Windows x86 ZIP，将其中的 ASI、INI 和 `_rq_trainer` 目录放入游戏根目录。已有旧版时先备份配置。
4. 从 Steam 启动游戏。按 **Insert** 呼出面板，按 **F9** 启停托管。键位和快进选项位于 `rq_trainer.ini`。

## 独立存档副本

数值、道具和托管可以直接使用。独立副本与未读记录读取需要 Python 3.12 或更新版本，以及 `siglus-ssu==0.5.10`。

```powershell
py -3 -m pip install siglus-ssu==0.5.10
```

若游戏找不到 Python，在 INI 的 `[Archive]` 下把 `PythonExecutable` 设置为本机 `pythonw.exe` 或 `python.exe` 的绝对路径。依赖也应安装到该解释器。

启动原版游戏，在「全收集」选项卡点击「打开副本／应用全局」。首次运行会用本机安装生成独立启动器和 `save_lab_en`，并在 `_rq_trainer/backups/archive-baseline` 保存可回滚的本地快照。在副本读取自己的 Quest 存档，再回活动室使用收集与回放。副本关闭时才能从原版面板修改副本全局收藏或重置副本。副本内的 Steam 游戏原生剧情仍可触发账号成就。

部分分支、楼层事件与结局需要按原流程进入。回放面板列出已识别的脚本入口和已读数。交互界面使用游戏本身现有的语音、立绘和文本资源。

## 编译和卸载

在 Visual Studio 的 x86 Native Tools 命令行中运行 `build.cmd`。编译成功后插件位于 `runtime/rq_trainer.asi`，脚本同时运行写入边界与寻路检查。

退出游戏后移走 `rq_trainer.asi` 即可停用。保留 `save_lab_en` 和备份可继续用于回滚。发行包仅提供修改器、配置和工具脚本。Ultimate ASI Loader、游戏及汉化资源按各自项目安装。

# The Backrooms — 第一人称低恐怖迷宫场景

C++ / OpenGL 3.3 核心帧渲染的课程项目：程序化生成的无限重复走廊，日光灯点光源（每 3 秒随机闪烁一次）、指数平方雾、角落小地图、手电筒 HUD。**零外部素材**——所有表面细节都是着色器里的程序化噪声。

| 走廊雾景 | 30° 坡道 | 黑暗房间 + 手电筒 |
|---|---|---|
| ![fog](docs/shot_01_corridor_fog.png) | ![slope](docs/shot_03_slope30.png) | ![flash](docs/shot_05_dark_room_flashlight.png) |

## 操作

| 按键 | 功能 |
|---|---|
| W / A / S / D | 移动，Shift 疾跑 |
| 鼠标 | 视角，滚轮缩放 FOV |
| J | 手电筒开关（左上角 HUD 绿=开 / 红=关） |
| H | 右下角小地图开关 |
| O | 全屏切换 |
| R | 重新生成随机迷宫 |
| Esc | 退出 |

命令行：`CVtest.exe [--seed N] [--at x z [yaw]] [--flash] [--dump <秒> <文件.ppm>]`

## 目录结构

```
CVtest.sln                解决方案（VS2022，仅 x64）
main.cpp                  入口：窗口/输入/灯选取/渲染循环
include/                  Camera.h / Shader.h / Level.h（程序化迷宫生成）
shaders/                  scene.vert/frag（主场景），map.vert/frag（小地图+HUD）
glad/                     OpenGL 3.3 loader（生成于 glad-generator，include + src）
third_party/glfw/         GLFW 3.4 头文件 + 预编译 glfw3.lib
third_party/glm/          GLM 0.9.8.5（header-only）
docs/                     环境部署教程 / 项目说明文档 / 截图
```

## 编译运行

1. 安装 Visual Studio 2022（"使用 C++ 的桌面开发"工作负载）；
2. 打开 `CVtest.sln`，选择 **Debug | x64**，直接 F5 运行——依赖已全部随仓库携带，无需额外配置路径；
3. 命令行构建：`msbuild CVtest.sln /p:Configuration=Debug /p:Platform=x64`。

着色器在 exe 启动时从 `shaders/` 相对路径加载；在 VS 里按 F5 调试即可（VS 默认以项目目录为工作目录，代码内置了向上 8 级查找，任何目录启动都能找到）。

## 技术要点

- **迷宫生成**（`include/Level.h`）：迭代 DFS 完美迷宫 + 30% 随机破墙成环；抬升台地按 9 格间距均匀散布，连接走廊自动生成约 30° 坡道；部分走廊收窄成 1.8 m 夹缝，个别房间高度错位 ±0.18 m。
- **光照**（`shaders/scene.frag`）：最近 8 盏灯做点光源求和，距离反比衰减；每盏灯每 3 秒周期内在随机时刻闪一下（瞬灭 + 回弹）；灯管自发光；手电筒为相机锥形光；重雾让拐角之外不可见；胶片颗粒 + 暗角 + 低饱和。
- **碰撞**：圆-格滑动碰撞（4 采样点）+ 夹缝 AABB 桩块，相机 Y 锁定 `floorAt(x,z)` 防穿地。

详细说明见 [docs/项目说明文档.md](docs/项目说明文档.md)，环境搭建见 [docs/环境部署教程.md](docs/环境部署教程.md)。

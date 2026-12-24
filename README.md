# VAXEE Hub

纯原生 Windows x64 C++ 编写的 VAXEE 鼠标桌面控制中心与托盘工具（单文件 285 KB，零外部依赖，托盘常驻工作集内存约 0.2 MB）。

## 下载使用

前往 [Releases 页面](https://github.com/yzkkkk/vaxee-hub/releases/latest) 直接下载 `VAXEE.Hub.exe`，无需安装、无需解压，双击即可运行。

- 支持 Windows 10 / 11 x64
- 支持 VAXEE 有线直连及 1K / 4K / 8K 无线接收器
- 支持托盘实时电量显示、回报率 / 竞技模式 / Motion Sync / DPI 调节、开机自启动与休眠瞬时唤醒

## 目录结构

- `VAXEE Hub.exe` — 独立可执行程序（内置 VAXEE 图标与 HiDPI 清单）
- `native/main.cpp` — Win32 + GDI+ + Windows 11 Acrylic 液态玻璃界面与托盘逻辑
- `native/vaxee_hid.hpp` — 纯 Win32 HID 驱动（支持 VAXEE 鼠标有线与 1K / 4K / 8K 接收器）
- `native/resource.rc` & `native/app.manifest` — 图标与 PerMonitorV2 清单资源
- `assets/vaxee_hub.ico` & `assets/vaxee_hub.png` — VAXEE 官方矢量图标资源

## 重新编译（如需修改源码）

在 `native/` 目录下使用 Zig C++（或 MSVC / MinGW）即可编译：

```powershell
python -m ziglang rc resource.rc resource.res
python -m ziglang c++ -target x86_64-windows-gnu -std=c++17 -Os -s -municode "-Wl,--subsystem,windows" main.cpp resource.res -lgdiplus -ldwmapi -lshell32 -luser32 -lgdi32 -ladvapi32 -lole32 -o "..\VAXEE Hub.exe"
```

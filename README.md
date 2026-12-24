# VAXEE Hub

纯原生 Windows x64 C++ 编写的 VAXEE 鼠标桌面控制中心与托盘工具（单文件 282 KB，零外部依赖，常驻内存约 0.1–3.8 MB）。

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

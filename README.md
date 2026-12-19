# CGUI

CGUI 是一个轻量跨平台 C GUI 库，提供统一的 C99 API。Windows 使用 Win32，Linux 使用 X11，macOS 使用 Cocoa，不依赖 Qt、GTK 或 SDL。

支持窗口、标签、按钮、输入框、UTF-8 文本、事件回调、控件启停、手动布局和垂直自动布局。

## 直接调用：Linux x86_64

压缩包已附带编译好的 `prebuilt/linux-x86_64/libcgui.a`。将源程序与静态库链接即可：

```bash
cc your_app.c -Iinclude prebuilt/linux-x86_64/libcgui.a -lX11 -o your_app
```

也可以直接运行附带示例：

```bash
./prebuilt/linux-x86_64/cgui_demo
```

运行 GUI 需要有效的图形会话和 `DISPLAY`。如果系统缺少 X11 开发文件，Debian/Ubuntu 可安装 `libx11-dev`。

预编译库使用 GCC 13 在 Linux x86_64 上生成，其他处理器架构需要从源码重新构建。

## 从源码构建：Windows、Linux、macOS

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

构建完成后，程序示例为 `build/cgui_demo`；多配置生成器可能将其放在对应的配置子目录中。

安装到头文件和库目录：

```bash
cmake --install build --prefix /your/install/path
```

也可以直接把本目录加入现有 CMake 项目：

```cmake
add_subdirectory(path/to/CGUI)
target_link_libraries(your_app PRIVATE cgui)
```

## 最小调用流程

```c
#include "cgui.h"

static void clicked(cgui_widget *button, void *user_data) {
    cgui_app *app = (cgui_app *)user_data;
    (void)button;
    cgui_app_quit(app, 0);
}

int main(void) {
    cgui_app *app = cgui_app_create();
    if (app == 0) {
        return 1;
    }

    cgui_window *window = cgui_window_create(app, "Hello CGUI", 360, 140);
    if (window == 0) {
        cgui_app_destroy(app);
        return 1;
    }

    cgui_window_set_layout(window, CGUI_LAYOUT_VERTICAL, 20, 12);
    cgui_label_create(window, "Hello from C", (cgui_rect){0, 0, 320, 34});
    cgui_button_create(window, "Close", (cgui_rect){0, 0, 320, 40}, clicked, app);

    cgui_window_show(window);
    int result = cgui_app_run(app);
    cgui_app_destroy(app);
    return result;
}
```

完整输入框和回调示例见 `examples/demo.c`，全部 API 声明见 `include/cgui.h`。

## 使用约定

- 所有字符串使用 UTF-8。
- 所有 CGUI 函数应在创建应用的同一线程中调用。
- 应用统一管理窗口和控件；销毁窗口会同时销毁其控件。
- 垂直布局忽略控件的 x、y 和初始宽度，保留高度。
- 当前预编译产物及独立链接测试已在 Linux 完成；Windows 和 macOS 后端需在对应系统上构建和验证。

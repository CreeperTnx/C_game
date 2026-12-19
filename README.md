Ahhh, ahhh, ahhh, ahhh, ahhh!!! Why is there no lightweight, concise version? F**K, thank god I have AI, otherwise I’d just have to sit there waiting for the extension to download, YYYYEEEEAAAAHHHHH!!!

# CGUI: Making GUI Development in C Simple Again

Why should building a simple desktop tool in C require learning a massive framework, configuring complicated dependencies, and fighting your build system?

**CGUI says it shouldn’t.**

CGUI is a lightweight, cross-platform GUI library for C. It does not depend on third-party GUI toolkits such as Qt, GTK, or SDL. Instead, it wraps the native windowing capabilities provided by each operating system: Win32 on Windows, X11 on Linux, and Cocoa on macOS.

You only need to work with one concise, unified C API.

## Why CGUI?

- **Pure C API**: No complicated object hierarchies or additional interface-description languages to learn.
- **Native cross-platform backends**: The same application code uses the appropriate native windowing technology on each platform.
- **Essential widgets included**: Windows, text labels, buttons, and input fields are available out of the box.
- **Full UTF-8 support**: Use international text in window titles, labels, buttons, and input fields.
- **Callback-driven events**: Handle button clicks, text changes, and window-close requests through simple callbacks.
- **Two layout modes**: Choose precise manual positioning or a vertical layout that automatically stretches widget widths.
- **Automatic lifecycle management**: Destroying a window also cleans up its widgets, reducing repetitive cleanup code.

## Build an Interface in Just a Few Steps

```c
cgui_app *app = cgui_app_create();
cgui_window *window = cgui_window_create(app, "Hello, CGUI", 440, 290);

cgui_window_set_layout(window, CGUI_LAYOUT_VERTICAL, 20, 12);

cgui_label_create(
    window,
    "This is a GUI written in pure C",
    (cgui_rect){0, 0, 400, 34}
);

cgui_input_create(
    window,
    "Enter your name",
    (cgui_rect){0, 0, 400, 38}
);

cgui_button_create(
    window,
    "Confirm",
    (cgui_rect){0, 0, 400, 40},
    on_button_click,
    NULL
);

cgui_window_show(window);
cgui_app_run(app);
cgui_app_destroy(app);
```

There is no need to construct a complicated widget hierarchy, manually register numerous system objects, or fill your application code with platform-specific calls.

## Building Is Just as Simple

```bash
cmake -S . -B build
cmake --build build --parallel
./build/cgui_demo
```

Linux requires the system X11 development libraries. Windows and macOS use their respective system frameworks.

## Who Is CGUI For?

CGUI is especially suitable for small desktop tools, C programming education, functional prototypes, and projects that need a straightforward interface without adopting a large GUI framework.

It does not try to become an all-encompassing toolkit. Instead, it focuses on one practical goal:

**Helping you build a window in C with less effort.**

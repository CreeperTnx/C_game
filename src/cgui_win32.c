#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif

#include "cgui.h"

#include <windows.h>
#include <commctrl.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum cgui_widget_kind {
    WIDGET_LABEL,
    WIDGET_BUTTON,
    WIDGET_INPUT
} cgui_widget_kind;

struct cgui_app {
    HINSTANCE instance;
    ATOM window_class;
    wchar_t class_name[64];
    cgui_window *first_window;
    cgui_window *last_window;
    int running;
    int exit_code;
    char error[256];
};

struct cgui_window {
    cgui_app *app;
    HWND native;
    int width;
    int height;
    int creating;
    int linked;
    cgui_layout layout;
    int padding;
    int spacing;
    cgui_widget *first_widget;
    cgui_widget *last_widget;
    cgui_window *previous;
    cgui_window *next;
    cgui_window_close_callback close_callback;
    void *close_user_data;
};

struct cgui_widget {
    cgui_widget_kind kind;
    cgui_window *window;
    HWND native;
    cgui_rect bounds;
    char *text_cache;
    int updating;
    cgui_button_callback click_callback;
    void *click_user_data;
    cgui_input_callback change_callback;
    void *change_user_data;
    cgui_widget *previous;
    cgui_widget *next;
};

static LRESULT CALLBACK window_proc(HWND native, UINT message, WPARAM wparam, LPARAM lparam);

static void set_error(cgui_app *app, const char *message) {
    if (app != NULL) {
        snprintf(app->error, sizeof(app->error), "%s", message);
    }
}

static wchar_t *to_wide(cgui_app *app, const char *text) {
    int length;
    wchar_t *wide;

    if (text == NULL) {
        return NULL;
    }
    length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
    if (length == 0) {
        set_error(app, "Text must be valid UTF-8");
        return NULL;
    }
    wide = (wchar_t *)malloc((size_t)length * sizeof(*wide));
    if (wide == NULL) {
        set_error(app, "Not enough memory");
        return NULL;
    }
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, length) == 0) {
        free(wide);
        set_error(app, "Text conversion failed");
        return NULL;
    }
    return wide;
}

static char *from_wide(cgui_app *app, const wchar_t *wide) {
    int length;
    char *text;

    length = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    if (length == 0) {
        set_error(app, "Text conversion failed");
        return NULL;
    }
    text = (char *)malloc((size_t)length);
    if (text == NULL) {
        set_error(app, "Not enough memory");
        return NULL;
    }
    if (WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, length, NULL, NULL) == 0) {
        free(text);
        set_error(app, "Text conversion failed");
        return NULL;
    }
    return text;
}

static void layout_window(cgui_window *window) {
    cgui_widget *widget;
    int x;
    int y;
    int width;

    if (window->layout != CGUI_LAYOUT_VERTICAL) {
        return;
    }
    x = window->padding;
    y = window->padding;
    width = window->width - window->padding * 2;
    if (width < 1) {
        width = 1;
    }
    for (widget = window->first_widget; widget != NULL; widget = widget->next) {
        widget->bounds.x = x;
        widget->bounds.y = y;
        widget->bounds.width = width;
        MoveWindow(widget->native, x, y, width, widget->bounds.height, TRUE);
        y += widget->bounds.height + window->spacing;
    }
}

static void unlink_widget(cgui_widget *widget) {
    cgui_window *window = widget->window;

    if (widget->previous != NULL) {
        widget->previous->next = widget->next;
    } else {
        window->first_widget = widget->next;
    }
    if (widget->next != NULL) {
        widget->next->previous = widget->previous;
    } else {
        window->last_widget = widget->previous;
    }
}

static void unlink_window(cgui_window *window) {
    cgui_app *app = window->app;

    if (!window->linked) {
        return;
    }
    window->linked = 0;
    if (window->previous != NULL) {
        window->previous->next = window->next;
    } else {
        app->first_window = window->next;
    }
    if (window->next != NULL) {
        window->next->previous = window->previous;
    } else {
        app->last_window = window->previous;
    }
}

static void finalize_window(cgui_window *window) {
    cgui_app *app = window->app;
    cgui_widget *widget;

    unlink_window(window);
    widget = window->first_widget;
    while (widget != NULL) {
        cgui_widget *next = widget->next;
        free(widget->text_cache);
        free(widget);
        widget = next;
    }
    free(window);
    if (app->running && app->first_window == NULL) {
        PostQuitMessage(app->exit_code);
    }
}

cgui_app *cgui_app_create(void) {
    cgui_app *app = (cgui_app *)calloc(1, sizeof(*app));
    WNDCLASSEXW description;

    if (app == NULL) {
        return NULL;
    }
    app->instance = GetModuleHandleW(NULL);
    if (app->instance == NULL) {
        free(app);
        return NULL;
    }
    swprintf(app->class_name, sizeof(app->class_name) / sizeof(app->class_name[0]), L"CGUI_Window_%p", (void *)app);
    ZeroMemory(&description, sizeof(description));
    description.cbSize = sizeof(description);
    description.style = CS_HREDRAW | CS_VREDRAW;
    description.lpfnWndProc = window_proc;
    description.hInstance = app->instance;
    description.hCursor = LoadCursorW(NULL, IDC_ARROW);
    description.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    description.lpszClassName = app->class_name;
    app->window_class = RegisterClassExW(&description);
    if (app->window_class == 0) {
        free(app);
        return NULL;
    }
    return app;
}

void cgui_app_destroy(cgui_app *app) {
    if (app == NULL) {
        return;
    }
    app->running = 0;
    while (app->first_window != NULL) {
        cgui_window_destroy(app->first_window);
    }
    if (app->window_class != 0) {
        UnregisterClassW(app->class_name, app->instance);
    }
    free(app);
}

const char *cgui_app_last_error(const cgui_app *app) {
    return app != NULL ? app->error : "Invalid application";
}

cgui_window *cgui_window_create(cgui_app *app, const char *title, int width, int height) {
    cgui_window *window;
    wchar_t *wide_title;
    RECT adjusted;

    if (app == NULL || title == NULL || width <= 0 || height <= 0) {
        set_error(app, "Invalid window arguments");
        return NULL;
    }
    wide_title = to_wide(app, title);
    if (wide_title == NULL) {
        return NULL;
    }
    window = (cgui_window *)calloc(1, sizeof(*window));
    if (window == NULL) {
        free(wide_title);
        set_error(app, "Not enough memory");
        return NULL;
    }
    window->app = app;
    window->width = width;
    window->height = height;
    window->layout = CGUI_LAYOUT_MANUAL;
    window->padding = 12;
    window->spacing = 8;
    adjusted.left = 0;
    adjusted.top = 0;
    adjusted.right = width;
    adjusted.bottom = height;
    AdjustWindowRect(&adjusted, WS_OVERLAPPEDWINDOW, FALSE);
    window->creating = 1;
    window->native = CreateWindowExW(
        0,
        app->class_name,
        wide_title,
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        adjusted.right - adjusted.left,
        adjusted.bottom - adjusted.top,
        NULL,
        NULL,
        app->instance,
        window
    );
    window->creating = 0;
    free(wide_title);
    if (window->native == NULL) {
        finalize_window(window);
        set_error(app, "Could not create the native window");
        return NULL;
    }
    if (app->last_window != NULL) {
        app->last_window->next = window;
        window->previous = app->last_window;
    } else {
        app->first_window = window;
    }
    app->last_window = window;
    window->linked = 1;
    return window;
}

void cgui_window_destroy(cgui_window *window) {
    if (window == NULL) {
        return;
    }
    if (window->native != NULL && IsWindow(window->native)) {
        DestroyWindow(window->native);
    } else {
        finalize_window(window);
    }
}

void cgui_window_show(cgui_window *window) {
    if (window != NULL) {
        ShowWindow(window->native, SW_SHOW);
        UpdateWindow(window->native);
    }
}

void cgui_window_on_close(
    cgui_window *window,
    cgui_window_close_callback callback,
    void *user_data
) {
    if (window != NULL) {
        window->close_callback = callback;
        window->close_user_data = user_data;
    }
}

void cgui_window_set_layout(
    cgui_window *window,
    cgui_layout layout,
    int padding,
    int spacing
) {
    if (window == NULL) {
        return;
    }
    window->layout = layout;
    window->padding = padding > 0 ? padding : 0;
    window->spacing = spacing > 0 ? spacing : 0;
    layout_window(window);
}

static cgui_widget *widget_create(
    cgui_window *window,
    cgui_widget_kind kind,
    const wchar_t *text,
    cgui_rect bounds
) {
    cgui_widget *widget;
    const wchar_t *class_name;
    DWORD style;
    DWORD extended_style = 0;

    if (window == NULL || text == NULL || bounds.width <= 0 || bounds.height <= 0) {
        set_error(window != NULL ? window->app : NULL, "Invalid widget arguments");
        return NULL;
    }
    widget = (cgui_widget *)calloc(1, sizeof(*widget));
    if (widget == NULL) {
        set_error(window->app, "Not enough memory");
        return NULL;
    }
    widget->kind = kind;
    widget->window = window;
    widget->bounds = bounds;
    if (kind == WIDGET_LABEL) {
        class_name = L"STATIC";
        style = WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE;
    } else if (kind == WIDGET_BUTTON) {
        class_name = L"BUTTON";
        style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON;
    } else {
        class_name = L"EDIT";
        style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL;
        extended_style = WS_EX_CLIENTEDGE;
    }
    widget->native = CreateWindowExW(
        extended_style,
        class_name,
        text,
        style,
        bounds.x,
        bounds.y,
        bounds.width,
        bounds.height,
        window->native,
        NULL,
        window->app->instance,
        NULL
    );
    if (widget->native == NULL) {
        free(widget);
        set_error(window->app, "Could not create the native widget");
        return NULL;
    }
    SetWindowLongPtrW(widget->native, GWLP_USERDATA, (LONG_PTR)widget);
    SendMessageW(widget->native, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
    if (window->last_widget != NULL) {
        window->last_widget->next = widget;
        widget->previous = window->last_widget;
    } else {
        window->first_widget = widget;
    }
    window->last_widget = widget;
    layout_window(window);
    return widget;
}

cgui_widget *cgui_label_create(cgui_window *window, const char *text, cgui_rect bounds) {
    cgui_widget *label;
    wchar_t *wide_text;

    if (window == NULL) {
        return NULL;
    }
    wide_text = to_wide(window->app, text);
    if (wide_text == NULL) {
        return NULL;
    }
    label = widget_create(window, WIDGET_LABEL, wide_text, bounds);
    free(wide_text);
    return label;
}

cgui_widget *cgui_button_create(
    cgui_window *window,
    const char *text,
    cgui_rect bounds,
    cgui_button_callback callback,
    void *user_data
) {
    cgui_widget *button;
    wchar_t *wide_text;

    if (window == NULL) {
        return NULL;
    }
    wide_text = to_wide(window->app, text);
    if (wide_text == NULL) {
        return NULL;
    }
    button = widget_create(window, WIDGET_BUTTON, wide_text, bounds);
    free(wide_text);
    if (button != NULL) {
        button->click_callback = callback;
        button->click_user_data = user_data;
    }
    return button;
}

cgui_widget *cgui_input_create(cgui_window *window, const char *placeholder, cgui_rect bounds) {
    cgui_widget *input;
    wchar_t *wide_placeholder;

    if (window == NULL) {
        return NULL;
    }
    input = widget_create(window, WIDGET_INPUT, L"", bounds);
    if (input == NULL) {
        return NULL;
    }
    wide_placeholder = to_wide(window->app, placeholder != NULL ? placeholder : "");
    if (wide_placeholder == NULL) {
        cgui_widget_destroy(input);
        return NULL;
    }
    SendMessageW(input->native, EM_SETCUEBANNER, TRUE, (LPARAM)wide_placeholder);
    free(wide_placeholder);
    return input;
}

void cgui_widget_destroy(cgui_widget *widget) {
    cgui_window *window;

    if (widget == NULL) {
        return;
    }
    window = widget->window;
    unlink_widget(widget);
    SetWindowLongPtrW(widget->native, GWLP_USERDATA, 0);
    if (IsWindow(widget->native)) {
        DestroyWindow(widget->native);
    }
    free(widget->text_cache);
    free(widget);
    layout_window(window);
}

void cgui_widget_set_bounds(cgui_widget *widget, cgui_rect bounds) {
    if (widget == NULL || bounds.width <= 0 || bounds.height <= 0) {
        return;
    }
    widget->bounds = bounds;
    MoveWindow(widget->native, bounds.x, bounds.y, bounds.width, bounds.height, TRUE);
    layout_window(widget->window);
}

const char *cgui_widget_text(cgui_widget *widget) {
    int length;
    wchar_t *wide;
    char *text;

    if (widget == NULL) {
        return NULL;
    }
    length = GetWindowTextLengthW(widget->native);
    wide = (wchar_t *)malloc((size_t)(length + 1) * sizeof(*wide));
    if (wide == NULL) {
        set_error(widget->window->app, "Not enough memory");
        return NULL;
    }
    GetWindowTextW(widget->native, wide, length + 1);
    text = from_wide(widget->window->app, wide);
    free(wide);
    if (text == NULL) {
        return NULL;
    }
    free(widget->text_cache);
    widget->text_cache = text;
    return widget->text_cache;
}

int cgui_widget_set_text(cgui_widget *widget, const char *text) {
    wchar_t *wide;
    BOOL success;

    if (widget == NULL || text == NULL) {
        return -1;
    }
    wide = to_wide(widget->window->app, text);
    if (wide == NULL) {
        return -1;
    }
    widget->updating = 1;
    success = SetWindowTextW(widget->native, wide);
    widget->updating = 0;
    free(wide);
    if (!success) {
        set_error(widget->window->app, "Could not update the widget text");
        return -1;
    }
    free(widget->text_cache);
    widget->text_cache = NULL;
    return 0;
}

void cgui_widget_set_enabled(cgui_widget *widget, int enabled) {
    if (widget != NULL) {
        EnableWindow(widget->native, enabled != 0);
    }
}

void cgui_input_on_change(
    cgui_widget *input,
    cgui_input_callback callback,
    void *user_data
) {
    if (input != NULL && input->kind == WIDGET_INPUT) {
        input->change_callback = callback;
        input->change_user_data = user_data;
    }
}

static LRESULT CALLBACK window_proc(HWND native, UINT message, WPARAM wparam, LPARAM lparam) {
    cgui_window *window = (cgui_window *)GetWindowLongPtrW(native, GWLP_USERDATA);

    if (message == WM_NCCREATE) {
        CREATESTRUCTW *create = (CREATESTRUCTW *)lparam;
        window = (cgui_window *)create->lpCreateParams;
        window->native = native;
        SetWindowLongPtrW(native, GWLP_USERDATA, (LONG_PTR)window);
    }
    if (window == NULL) {
        return DefWindowProcW(native, message, wparam, lparam);
    }
    switch (message) {
        case WM_SIZE:
            window->width = LOWORD(lparam);
            window->height = HIWORD(lparam);
            layout_window(window);
            return 0;
        case WM_COMMAND:
            if (lparam != 0) {
                HWND control = (HWND)lparam;
                cgui_widget *widget = (cgui_widget *)GetWindowLongPtrW(control, GWLP_USERDATA);
                int notification = HIWORD(wparam);
                if (widget != NULL && widget->kind == WIDGET_BUTTON && notification == BN_CLICKED &&
                    widget->click_callback != NULL) {
                    widget->click_callback(widget, widget->click_user_data);
                    return 0;
                }
                if (widget != NULL && widget->kind == WIDGET_INPUT && notification == EN_CHANGE &&
                    !widget->updating && widget->change_callback != NULL) {
                    widget->change_callback(widget, widget->change_user_data);
                    return 0;
                }
            }
            break;
        case WM_CLOSE:
            if (window->close_callback != NULL) {
                window->close_callback(window, window->close_user_data);
            }
            cgui_window_destroy(window);
            return 0;
        case WM_DESTROY:
            if (window->creating) {
                window->native = NULL;
            } else {
                finalize_window(window);
            }
            return 0;
        default:
            break;
    }
    return DefWindowProcW(native, message, wparam, lparam);
}

int cgui_app_run(cgui_app *app) {
    MSG message;

    if (app == NULL) {
        return -1;
    }
    if (app->first_window == NULL) {
        return 0;
    }
    app->running = 1;
    app->exit_code = 0;
    for (;;) {
        BOOL result = GetMessageW(&message, NULL, 0, 0);
        if (result == -1) {
            app->running = 0;
            app->exit_code = -1;
            set_error(app, "The Windows message loop failed");
            break;
        }
        if (result == 0) {
            app->running = 0;
            app->exit_code = (int)message.wParam;
            break;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return app->exit_code;
}

void cgui_app_quit(cgui_app *app, int exit_code) {
    if (app != NULL) {
        app->exit_code = exit_code;
        if (app->running) {
            PostQuitMessage(exit_code);
        }
    }
}

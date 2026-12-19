#ifndef CGUI_H_INCLUDED
#define CGUI_H_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cgui_app cgui_app;
typedef struct cgui_window cgui_window;
typedef struct cgui_widget cgui_widget;

typedef struct cgui_rect {
    int x;
    int y;
    int width;
    int height;
} cgui_rect;

typedef enum cgui_layout {
    CGUI_LAYOUT_MANUAL = 0,
    CGUI_LAYOUT_VERTICAL = 1
} cgui_layout;

typedef void (*cgui_button_callback)(cgui_widget *button, void *user_data);
typedef void (*cgui_input_callback)(cgui_widget *input, void *user_data);
typedef void (*cgui_window_close_callback)(cgui_window *window, void *user_data);

/* 所有函数都应在创建应用的同一线程中调用，所有字符串均使用 UTF-8。 */
cgui_app *cgui_app_create(void);
void cgui_app_destroy(cgui_app *app);
int cgui_app_run(cgui_app *app);
void cgui_app_quit(cgui_app *app, int exit_code);
const char *cgui_app_last_error(const cgui_app *app);

/* 窗口和控件由应用统一管理，也可提前销毁；销毁窗口会同时销毁其控件。 */
cgui_window *cgui_window_create(cgui_app *app, const char *title, int width, int height);
void cgui_window_destroy(cgui_window *window);
void cgui_window_show(cgui_window *window);
/* 系统请求关闭时调用，随后窗口自动销毁；回调中不要重复销毁当前窗口或应用。 */
void cgui_window_on_close(cgui_window *window, cgui_window_close_callback callback, void *user_data);

/* 垂直布局忽略控件的 x、y、width，并保留 height；手动布局使用完整矩形。 */
void cgui_window_set_layout(cgui_window *window, cgui_layout layout, int padding, int spacing);

cgui_widget *cgui_label_create(cgui_window *window, const char *text, cgui_rect bounds);
cgui_widget *cgui_button_create(
    cgui_window *window,
    const char *text,
    cgui_rect bounds,
    cgui_button_callback callback,
    void *user_data
);
cgui_widget *cgui_input_create(cgui_window *window, const char *placeholder, cgui_rect bounds);
void cgui_widget_destroy(cgui_widget *widget);
void cgui_widget_set_bounds(cgui_widget *widget, cgui_rect bounds);

/* 返回的文本由控件持有，在下一次修改或读取文本前有效。 */
const char *cgui_widget_text(cgui_widget *widget);
int cgui_widget_set_text(cgui_widget *widget, const char *text);
void cgui_widget_set_enabled(cgui_widget *widget, int enabled);
void cgui_input_on_change(cgui_widget *input, cgui_input_callback callback, void *user_data);

#ifdef __cplusplus
}
#endif

#endif

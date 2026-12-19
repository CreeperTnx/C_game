#include "cgui.h"

#include <stdio.h>

typedef struct demo_context {
    cgui_widget *input;
    cgui_widget *button;
    cgui_widget *output;
} demo_context;

static void update_button(cgui_widget *input, void *user_data) {
    demo_context *context = (demo_context *)user_data;
    const char *text = cgui_widget_text(input);

    cgui_widget_set_enabled(context->button, text != NULL && text[0] != '\0');
}

static void greet(cgui_widget *button, void *user_data) {
    demo_context *context = (demo_context *)user_data;
    const char *name = cgui_widget_text(context->input);
    char message[256];

    (void)button;
    if (name == NULL || name[0] == '\0') {
        cgui_widget_set_text(context->output, "请先输入你的名字。");
        return;
    }
    snprintf(message, sizeof(message), "你好，%s！这是一个纯 C 接口。", name);
    cgui_widget_set_text(context->output, message);
}

int main(void) {
    cgui_app *app = cgui_app_create();
    cgui_window *window;
    demo_context context;
    cgui_widget *title;
    cgui_widget *description;
    int exit_code;

    if (app == NULL) {
        fprintf(stderr, "无法初始化 GUI；Linux 下请确认 DISPLAY 可用。\n");
        return 1;
    }
    window = cgui_window_create(app, "CGUI 示例", 440, 290);
    if (window == NULL) {
        fprintf(stderr, "%s\n", cgui_app_last_error(app));
        cgui_app_destroy(app);
        return 1;
    }
    cgui_window_set_layout(window, CGUI_LAYOUT_VERTICAL, 20, 12);

    title = cgui_label_create(window, "CGUI：原生 C 语言 GUI", (cgui_rect){0, 0, 400, 34});
    description = cgui_label_create(
        window,
        "无需 Qt、GTK 或 SDL，直接使用系统窗口。",
        (cgui_rect){0, 0, 400, 42}
    );
    context.input = cgui_input_create(window, "请输入你的名字", (cgui_rect){0, 0, 400, 38});
    context.button = cgui_button_create(
        window,
        "生成问候",
        (cgui_rect){0, 0, 400, 40},
        greet,
        &context
    );
    context.output = cgui_label_create(
        window,
        "输入内容后，点击按钮。",
        (cgui_rect){0, 0, 400, 48}
    );
    if (title == NULL || description == NULL || context.input == NULL ||
        context.button == NULL || context.output == NULL) {
        fprintf(stderr, "%s\n", cgui_app_last_error(app));
        cgui_app_destroy(app);
        return 1;
    }

    cgui_input_on_change(context.input, update_button, &context);
    cgui_widget_set_enabled(context.button, 0);
    cgui_window_show(window);
    exit_code = cgui_app_run(app);
    cgui_app_destroy(app);
    return exit_code;
}

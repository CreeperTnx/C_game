#include "cgui.h"

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum cgui_widget_kind {
    WIDGET_LABEL,
    WIDGET_BUTTON,
    WIDGET_INPUT
} cgui_widget_kind;

typedef struct cgui_colors {
    unsigned long window_background;
    unsigned long text;
    unsigned long border;
    unsigned long button;
    unsigned long button_pressed;
    unsigned long input_background;
    unsigned long muted;
    unsigned long focus;
} cgui_colors;

struct cgui_app {
    Display *display;
    int screen;
    Atom wm_delete_window;
    Atom utf8_string;
    Atom net_wm_name;
    XIM input_method;
    XFontSet font_set;
    GC gc;
    cgui_colors colors;
    cgui_window *first_window;
    cgui_window *last_window;
    cgui_widget *focused_input;
    int running;
    int exit_code;
    char error[256];
};

struct cgui_window {
    cgui_app *app;
    Window native;
    int width;
    int height;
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
    Window native;
    cgui_rect bounds;
    char *text;
    char *placeholder;
    size_t cursor;
    int enabled;
    int pressed;
    int focused;
    XIC input_context;
    cgui_button_callback click_callback;
    void *click_user_data;
    cgui_input_callback change_callback;
    void *change_user_data;
    cgui_widget *previous;
    cgui_widget *next;
};

static void set_error(cgui_app *app, const char *message) {
    if (app != NULL) {
        snprintf(app->error, sizeof(app->error), "%s", message);
    }
}

static char *copy_string(const char *value) {
    size_t length;
    char *copy;

    if (value == NULL) {
        return NULL;
    }
    length = strlen(value);
    copy = (char *)malloc(length + 1);
    if (copy != NULL) {
        memcpy(copy, value, length + 1);
    }
    return copy;
}

static unsigned long load_color(cgui_app *app, const char *name, unsigned long fallback) {
    XColor color;

    if (XParseColor(app->display, DefaultColormap(app->display, app->screen), name, &color) &&
        XAllocColor(app->display, DefaultColormap(app->display, app->screen), &color)) {
        return color.pixel;
    }
    return fallback;
}

static int text_baseline(cgui_app *app, int height) {
    XFontSetExtents *extents = XExtentsOfFontSet(app->font_set);

    return (height - extents->max_logical_extent.height) / 2 - extents->max_ink_extent.y;
}

static void draw_widget(cgui_widget *widget);

static void focus_input(cgui_window *window, cgui_widget *input) {
    cgui_app *app = window->app;
    cgui_widget *old;

    if (input != NULL && !input->enabled) {
        input = NULL;
    }
    old = app->focused_input;
    if (old == input) {
        return;
    }
    if (old != NULL) {
        old->focused = 0;
        if (old->input_context != NULL) {
            XUnsetICFocus(old->input_context);
        }
        draw_widget(old);
    }
    app->focused_input = input;
    if (input != NULL && input->enabled) {
        input->focused = 1;
        XSetInputFocus(app->display, input->native, RevertToParent, CurrentTime);
        if (input->input_context != NULL) {
            XSetICFocus(input->input_context);
        }
        draw_widget(input);
    } else {
        XSetInputFocus(app->display, window->native, RevertToParent, CurrentTime);
    }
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
        XMoveResizeWindow(
            window->app->display,
            widget->native,
            x,
            y,
            (unsigned int)width,
            (unsigned int)widget->bounds.height
        );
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
    widget->previous = NULL;
    widget->next = NULL;
}

static void free_widget(cgui_widget *widget, int destroy_native) {
    cgui_app *app = widget->window->app;

    if (app->focused_input == widget) {
        app->focused_input = NULL;
    }
    unlink_widget(widget);
    if (widget->input_context != NULL) {
        XDestroyIC(widget->input_context);
    }
    if (destroy_native) {
        XDestroyWindow(app->display, widget->native);
    }
    free(widget->text);
    free(widget->placeholder);
    free(widget);
}

static void unlink_window(cgui_window *window) {
    cgui_app *app = window->app;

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

void cgui_window_destroy(cgui_window *window) {
    cgui_app *app;

    if (window == NULL) {
        return;
    }
    app = window->app;
    unlink_window(window);
    while (window->first_widget != NULL) {
        free_widget(window->first_widget, 1);
    }
    XDestroyWindow(app->display, window->native);
    free(window);
    if (app->running && app->first_window == NULL) {
        app->running = 0;
    }
}

void cgui_app_destroy(cgui_app *app) {
    if (app == NULL) {
        return;
    }
    app->running = 0;
    while (app->first_window != NULL) {
        cgui_window_destroy(app->first_window);
    }
    if (app->gc != NULL) {
        XFreeGC(app->display, app->gc);
    }
    if (app->font_set != NULL) {
        XFreeFontSet(app->display, app->font_set);
    }
    if (app->input_method != NULL) {
        XCloseIM(app->input_method);
    }
    if (app->display != NULL) {
        XCloseDisplay(app->display);
    }
    free(app);
}

cgui_app *cgui_app_create(void) {
    cgui_app *app = (cgui_app *)calloc(1, sizeof(*app));
    char **missing = NULL;
    int missing_count = 0;
    char *default_string = NULL;

    if (app == NULL) {
        return NULL;
    }
    setlocale(LC_CTYPE, "");
    XSetLocaleModifiers("");
    app->display = XOpenDisplay(NULL);
    if (app->display == NULL) {
        free(app);
        return NULL;
    }
    app->screen = DefaultScreen(app->display);
    app->wm_delete_window = XInternAtom(app->display, "WM_DELETE_WINDOW", False);
    app->utf8_string = XInternAtom(app->display, "UTF8_STRING", False);
    app->net_wm_name = XInternAtom(app->display, "_NET_WM_NAME", False);
    app->input_method = XOpenIM(app->display, NULL, NULL, NULL);
    app->font_set = XCreateFontSet(
        app->display,
        "-*-*-medium-r-normal--14-*-*-*-*-*-*-*",
        &missing,
        &missing_count,
        &default_string
    );
    if (missing != NULL) {
        XFreeStringList(missing);
    }
    if (app->font_set == NULL) {
        XCloseDisplay(app->display);
        free(app);
        return NULL;
    }
    app->gc = XCreateGC(app->display, RootWindow(app->display, app->screen), 0, NULL);
    if (app->gc == NULL) {
        XFreeFontSet(app->display, app->font_set);
        if (app->input_method != NULL) {
            XCloseIM(app->input_method);
        }
        XCloseDisplay(app->display);
        free(app);
        return NULL;
    }
    app->colors.window_background = load_color(
        app, "#F3F4F6", WhitePixel(app->display, app->screen)
    );
    app->colors.text = load_color(app, "#111827", BlackPixel(app->display, app->screen));
    app->colors.border = load_color(app, "#9CA3AF", BlackPixel(app->display, app->screen));
    app->colors.button = load_color(app, "#FFFFFF", WhitePixel(app->display, app->screen));
    app->colors.button_pressed = load_color(app, "#D1D5DB", WhitePixel(app->display, app->screen));
    app->colors.input_background = load_color(app, "#FFFFFF", WhitePixel(app->display, app->screen));
    app->colors.muted = load_color(app, "#6B7280", BlackPixel(app->display, app->screen));
    app->colors.focus = load_color(app, "#2563EB", BlackPixel(app->display, app->screen));
    return app;
}

const char *cgui_app_last_error(const cgui_app *app) {
    return app != NULL ? app->error : "Invalid application";
}

cgui_window *cgui_window_create(cgui_app *app, const char *title, int width, int height) {
    cgui_window *window;

    if (app == NULL || title == NULL || width <= 0 || height <= 0) {
        set_error(app, "Invalid window arguments");
        return NULL;
    }
    window = (cgui_window *)calloc(1, sizeof(*window));
    if (window == NULL) {
        set_error(app, "Not enough memory");
        return NULL;
    }
    window->app = app;
    window->width = width;
    window->height = height;
    window->layout = CGUI_LAYOUT_MANUAL;
    window->padding = 12;
    window->spacing = 8;
    window->native = XCreateSimpleWindow(
        app->display,
        RootWindow(app->display, app->screen),
        0,
        0,
        (unsigned int)width,
        (unsigned int)height,
        0,
        app->colors.border,
        app->colors.window_background
    );
    if (window->native == None) {
        free(window);
        set_error(app, "Could not create the native window");
        return NULL;
    }
    XSelectInput(
        app->display,
        window->native,
        ExposureMask | StructureNotifyMask | ButtonPressMask
    );
    XStoreName(app->display, window->native, title);
    XChangeProperty(
        app->display,
        window->native,
        app->net_wm_name,
        app->utf8_string,
        8,
        PropModeReplace,
        (const unsigned char *)title,
        (int)strlen(title)
    );
    XSetWMProtocols(app->display, window->native, &app->wm_delete_window, 1);
    if (app->last_window != NULL) {
        app->last_window->next = window;
        window->previous = app->last_window;
    } else {
        app->first_window = window;
    }
    app->last_window = window;
    return window;
}

void cgui_window_show(cgui_window *window) {
    if (window != NULL) {
        XMapRaised(window->app->display, window->native);
        XFlush(window->app->display);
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
    const char *text,
    cgui_rect bounds
) {
    cgui_app *app;
    cgui_widget *widget;
    long event_mask;
    unsigned long background;

    if (window == NULL || text == NULL || bounds.width <= 0 || bounds.height <= 0) {
        set_error(window != NULL ? window->app : NULL, "Invalid widget arguments");
        return NULL;
    }
    app = window->app;
    widget = (cgui_widget *)calloc(1, sizeof(*widget));
    if (widget == NULL) {
        set_error(app, "Not enough memory");
        return NULL;
    }
    widget->kind = kind;
    widget->window = window;
    widget->bounds = bounds;
    widget->enabled = 1;
    widget->text = copy_string(text);
    if (widget->text == NULL) {
        free(widget);
        set_error(app, "Not enough memory");
        return NULL;
    }
    background = kind == WIDGET_LABEL ? app->colors.window_background :
        (kind == WIDGET_INPUT ? app->colors.input_background : app->colors.button);
    widget->native = XCreateSimpleWindow(
        app->display,
        window->native,
        bounds.x,
        bounds.y,
        (unsigned int)bounds.width,
        (unsigned int)bounds.height,
        0,
        app->colors.border,
        background
    );
    if (widget->native == None) {
        free(widget->text);
        free(widget);
        set_error(app, "Could not create the native widget");
        return NULL;
    }
    event_mask = ExposureMask;
    if (kind == WIDGET_BUTTON) {
        event_mask |= ButtonPressMask | ButtonReleaseMask | EnterWindowMask | LeaveWindowMask;
    } else if (kind == WIDGET_INPUT) {
        event_mask |= ButtonPressMask | KeyPressMask | FocusChangeMask;
        if (app->input_method != NULL) {
            widget->input_context = XCreateIC(
                app->input_method,
                XNInputStyle,
                XIMPreeditNothing | XIMStatusNothing,
                XNClientWindow,
                widget->native,
                XNFocusWindow,
                widget->native,
                NULL
            );
        }
    }
    XSelectInput(app->display, widget->native, event_mask);
    XMapWindow(app->display, widget->native);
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
    return widget_create(window, WIDGET_LABEL, text, bounds);
}

cgui_widget *cgui_button_create(
    cgui_window *window,
    const char *text,
    cgui_rect bounds,
    cgui_button_callback callback,
    void *user_data
) {
    cgui_widget *button = widget_create(window, WIDGET_BUTTON, text, bounds);

    if (button != NULL) {
        button->click_callback = callback;
        button->click_user_data = user_data;
    }
    return button;
}

cgui_widget *cgui_input_create(cgui_window *window, const char *placeholder, cgui_rect bounds) {
    cgui_widget *input = widget_create(window, WIDGET_INPUT, "", bounds);

    if (input == NULL) {
        return NULL;
    }
    input->placeholder = copy_string(placeholder != NULL ? placeholder : "");
    if (input->placeholder == NULL) {
        cgui_widget_destroy(input);
        set_error(window->app, "Not enough memory");
        return NULL;
    }
    return input;
}

void cgui_widget_destroy(cgui_widget *widget) {
    cgui_window *window;

    if (widget == NULL) {
        return;
    }
    window = widget->window;
    free_widget(widget, 1);
    layout_window(window);
}

void cgui_widget_set_bounds(cgui_widget *widget, cgui_rect bounds) {
    if (widget == NULL || bounds.width <= 0 || bounds.height <= 0) {
        return;
    }
    widget->bounds = bounds;
    XMoveResizeWindow(
        widget->window->app->display,
        widget->native,
        bounds.x,
        bounds.y,
        (unsigned int)bounds.width,
        (unsigned int)bounds.height
    );
    layout_window(widget->window);
}

const char *cgui_widget_text(cgui_widget *widget) {
    return widget != NULL ? widget->text : NULL;
}

int cgui_widget_set_text(cgui_widget *widget, const char *text) {
    char *copy;

    if (widget == NULL || text == NULL) {
        return -1;
    }
    copy = copy_string(text);
    if (copy == NULL) {
        set_error(widget->window->app, "Not enough memory");
        return -1;
    }
    free(widget->text);
    widget->text = copy;
    widget->cursor = strlen(copy);
    draw_widget(widget);
    return 0;
}

void cgui_widget_set_enabled(cgui_widget *widget, int enabled) {
    if (widget == NULL) {
        return;
    }
    widget->enabled = enabled != 0;
    if (!widget->enabled) {
        widget->pressed = 0;
        if (widget->focused) {
            focus_input(widget->window, NULL);
        }
    }
    draw_widget(widget);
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

static void set_fill_color(cgui_app *app, unsigned long color) {
    XSetForeground(app->display, app->gc, color);
}

static void draw_text(cgui_widget *widget, const char *text, int x, int y, unsigned long color) {
    cgui_app *app = widget->window->app;

    set_fill_color(app, color);
    Xutf8DrawString(
        app->display,
        widget->native,
        app->font_set,
        app->gc,
        x,
        y,
        text,
        (int)strlen(text)
    );
}

static void draw_widget(cgui_widget *widget) {
    cgui_app *app;
    XRectangle clip;
    int width;
    int height;
    int baseline;
    unsigned long foreground;

    if (widget == NULL) {
        return;
    }
    app = widget->window->app;
    width = widget->bounds.width;
    height = widget->bounds.height;
    if (width <= 0 || height <= 0) {
        return;
    }
    clip.x = 0;
    clip.y = 0;
    clip.width = (unsigned short)width;
    clip.height = (unsigned short)height;
    XSetClipRectangles(app->display, app->gc, 0, 0, &clip, 1, Unsorted);
    baseline = text_baseline(app, height);
    foreground = widget->enabled ? app->colors.text : app->colors.muted;

    if (widget->kind == WIDGET_LABEL) {
        set_fill_color(app, app->colors.window_background);
        XFillRectangle(app->display, widget->native, app->gc, 0, 0, (unsigned int)width, (unsigned int)height);
        draw_text(widget, widget->text, 0, baseline, foreground);
    } else if (widget->kind == WIDGET_BUTTON) {
        set_fill_color(app, widget->pressed ? app->colors.button_pressed : app->colors.button);
        XFillRectangle(app->display, widget->native, app->gc, 0, 0, (unsigned int)width, (unsigned int)height);
        set_fill_color(app, app->colors.border);
        XDrawRectangle(app->display, widget->native, app->gc, 0, 0, (unsigned int)(width - 1), (unsigned int)(height - 1));
        {
            int text_width = Xutf8TextEscapement(app->font_set, widget->text, (int)strlen(widget->text));
            int x = (width - text_width) / 2;
            if (x < 4) {
                x = 4;
            }
            draw_text(widget, widget->text, x, baseline, foreground);
        }
    } else {
        const char *visible_text = widget->text[0] != '\0' ? widget->text : widget->placeholder;
        unsigned long text_color = widget->text[0] != '\0' ? foreground : app->colors.muted;

        set_fill_color(app, app->colors.input_background);
        XFillRectangle(app->display, widget->native, app->gc, 0, 0, (unsigned int)width, (unsigned int)height);
        set_fill_color(app, widget->focused ? app->colors.focus : app->colors.border);
        XDrawRectangle(app->display, widget->native, app->gc, 0, 0, (unsigned int)(width - 1), (unsigned int)(height - 1));
        if (widget->focused) {
            XDrawRectangle(app->display, widget->native, app->gc, 1, 1, (unsigned int)(width - 3), (unsigned int)(height - 3));
        }
        if (visible_text != NULL) {
            draw_text(widget, visible_text, 6, baseline, text_color);
        }
        if (widget->focused) {
            int cursor_width = Xutf8TextEscapement(app->font_set, widget->text, (int)widget->cursor);
            set_fill_color(app, app->colors.text);
            XDrawLine(app->display, widget->native, app->gc, 6 + cursor_width, 5, 6 + cursor_width, height - 6);
        }
    }
    XSetClipMask(app->display, app->gc, None);
    XFlush(app->display);
}

static cgui_window *find_window(cgui_app *app, Window native) {
    cgui_window *window;

    for (window = app->first_window; window != NULL; window = window->next) {
        if (window->native == native) {
            return window;
        }
    }
    return NULL;
}

static cgui_widget *find_widget(cgui_window *window, Window native) {
    cgui_widget *widget;

    for (widget = window->first_widget; widget != NULL; widget = widget->next) {
        if (widget->native == native) {
            return widget;
        }
    }
    return NULL;
}

static size_t previous_character(const char *text, size_t position) {
    if (position == 0) {
        return 0;
    }
    --position;
    while (position > 0 && (((unsigned char)text[position] & 0xC0U) == 0x80U)) {
        --position;
    }
    return position;
}

static size_t next_character(const char *text, size_t position) {
    size_t length = strlen(text);

    if (position >= length) {
        return length;
    }
    ++position;
    while (position < length && (((unsigned char)text[position] & 0xC0U) == 0x80U)) {
        ++position;
    }
    return position;
}

static void notify_input_changed(cgui_widget *input) {
    draw_widget(input);
    if (input->change_callback != NULL) {
        input->change_callback(input, input->change_user_data);
    }
}

static void insert_text(cgui_widget *input, const char *text, size_t count) {
    size_t old_length = strlen(input->text);
    char *updated = (char *)malloc(old_length + count + 1);

    if (updated == NULL) {
        set_error(input->window->app, "Not enough memory");
        return;
    }
    memcpy(updated, input->text, input->cursor);
    memcpy(updated + input->cursor, text, count);
    memcpy(updated + input->cursor + count, input->text + input->cursor, old_length - input->cursor + 1);
    free(input->text);
    input->text = updated;
    input->cursor += count;
    notify_input_changed(input);
}

static void erase_range(cgui_widget *input, size_t start, size_t end) {
    size_t length = strlen(input->text);

    if (start >= end || end > length) {
        return;
    }
    memmove(input->text + start, input->text + end, length - end + 1);
    input->cursor = start;
    notify_input_changed(input);
}

static void handle_key(cgui_widget *input, XKeyEvent *event) {
    KeySym key = XLookupKeysym(event, 0);
    char buffer[128];
    int count = 0;

    if (!input->enabled || !input->focused) {
        return;
    }
    if (key == XK_BackSpace) {
        size_t start = previous_character(input->text, input->cursor);
        erase_range(input, start, input->cursor);
        return;
    }
    if (key == XK_Delete) {
        size_t end = next_character(input->text, input->cursor);
        erase_range(input, input->cursor, end);
        return;
    }
    if (key == XK_Left) {
        input->cursor = previous_character(input->text, input->cursor);
        draw_widget(input);
        return;
    }
    if (key == XK_Right) {
        input->cursor = next_character(input->text, input->cursor);
        draw_widget(input);
        return;
    }
    if (key == XK_Home) {
        input->cursor = 0;
        draw_widget(input);
        return;
    }
    if (key == XK_End) {
        input->cursor = strlen(input->text);
        draw_widget(input);
        return;
    }
    if (key == XK_Return || key == XK_KP_Enter || key == XK_Tab ||
        (event->state & (ControlMask | Mod1Mask)) != 0) {
        return;
    }
    if (input->input_context != NULL) {
        Status status = 0;
        count = Xutf8LookupString(
            input->input_context,
            event,
            buffer,
            (int)sizeof(buffer) - 1,
            &key,
            &status
        );
        if (status == XBufferOverflow || (status != XLookupChars && status != XLookupBoth)) {
            return;
        }
    } else {
        count = XLookupString(event, buffer, (int)sizeof(buffer) - 1, &key, NULL);
    }
    if (count > 0) {
        insert_text(input, buffer, (size_t)count);
    }
}

static void handle_event(cgui_app *app, XEvent *event) {
    cgui_window *window = NULL;
    cgui_widget *widget = NULL;

    if (event->type != ClientMessage) {
        window = find_window(app, event->xany.window);
        if (window == NULL) {
            return;
        }
        widget = find_widget(window, event->xany.window);
    }
    switch (event->type) {
        case Expose:
            if (widget != NULL && event->xexpose.count == 0) {
                draw_widget(widget);
            }
            break;
        case ConfigureNotify:
            if (widget == NULL && (window->width != event->xconfigure.width ||
                                   window->height != event->xconfigure.height)) {
                window->width = event->xconfigure.width;
                window->height = event->xconfigure.height;
                layout_window(window);
            }
            break;
        case ButtonPress:
            if (widget != NULL && widget->enabled && widget->kind == WIDGET_BUTTON &&
                event->xbutton.button == Button1) {
                widget->pressed = 1;
                draw_widget(widget);
            } else if (widget != NULL && widget->enabled && widget->kind == WIDGET_INPUT &&
                       event->xbutton.button == Button1) {
                focus_input(window, widget);
            } else if (widget == NULL) {
                focus_input(window, NULL);
            }
            break;
        case ButtonRelease:
            if (widget != NULL && widget->kind == WIDGET_BUTTON && widget->pressed &&
                event->xbutton.button == Button1) {
                widget->pressed = 0;
                draw_widget(widget);
                if (event->xbutton.x >= 0 && event->xbutton.y >= 0 &&
                    event->xbutton.x < widget->bounds.width &&
                    event->xbutton.y < widget->bounds.height &&
                    widget->click_callback != NULL) {
                    widget->click_callback(widget, widget->click_user_data);
                }
            }
            break;
        case LeaveNotify:
            if (widget != NULL && widget->kind == WIDGET_BUTTON && widget->pressed) {
                widget->pressed = 0;
                draw_widget(widget);
            }
            break;
        case FocusIn:
            if (widget != NULL && widget->kind == WIDGET_INPUT) {
                widget->focused = 1;
                app->focused_input = widget;
                if (widget->input_context != NULL) {
                    XSetICFocus(widget->input_context);
                }
                draw_widget(widget);
            }
            break;
        case FocusOut:
            if (widget != NULL && widget->kind == WIDGET_INPUT) {
                widget->focused = 0;
                if (app->focused_input == widget) {
                    app->focused_input = NULL;
                }
                if (widget->input_context != NULL) {
                    XUnsetICFocus(widget->input_context);
                }
                draw_widget(widget);
            }
            break;
        case KeyPress:
            if (widget != NULL && widget->kind == WIDGET_INPUT) {
                handle_key(widget, &event->xkey);
            }
            break;
        case ClientMessage:
            if ((Atom)event->xclient.data.l[0] == app->wm_delete_window) {
                cgui_window *target = find_window(app, event->xclient.window);
                if (target != NULL) {
                    if (target->close_callback != NULL) {
                        target->close_callback(target, target->close_user_data);
                    }
                    cgui_window_destroy(target);
                }
            }
            break;
        default:
            break;
    }
}

int cgui_app_run(cgui_app *app) {
    if (app == NULL) {
        return -1;
    }
    app->running = 1;
    app->exit_code = 0;
    while (app->running && app->first_window != NULL) {
        XEvent event;
        XNextEvent(app->display, &event);
        if (!XFilterEvent(&event, event.xany.window)) {
            handle_event(app, &event);
        }
    }
    app->running = 0;
    return app->exit_code;
}

void cgui_app_quit(cgui_app *app, int exit_code) {
    if (app != NULL) {
        app->exit_code = exit_code;
        app->running = 0;
    }
}

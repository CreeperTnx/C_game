#include "cgui.h"

#import <Cocoa/Cocoa.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum cgui_widget_kind {
    WIDGET_LABEL,
    WIDGET_BUTTON,
    WIDGET_INPUT
} cgui_widget_kind;

@interface CGUIWindowDelegate : NSObject <NSWindowDelegate> {
@public
    cgui_window *owner;
}
@end

@interface CGUIButtonTarget : NSObject {
@public
    cgui_widget *owner;
}
- (void)clicked:(id)sender;
@end

@interface CGUIInputTarget : NSObject <NSTextFieldDelegate> {
@public
    cgui_widget *owner;
}
@end

struct cgui_app {
    NSApplication *application;
    cgui_window *first_window;
    cgui_window *last_window;
    int running;
    int exit_code;
    char error[256];
};

struct cgui_window {
    cgui_app *app;
    NSWindow *native;
    CGUIWindowDelegate *delegate;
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
    NSView *native;
    id target;
    cgui_rect bounds;
    char *text_cache;
    cgui_button_callback click_callback;
    void *click_user_data;
    cgui_input_callback change_callback;
    void *change_user_data;
    cgui_widget *previous;
    cgui_widget *next;
};

static void finalize_window(cgui_window *window);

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

static NSString *to_nsstring(cgui_app *app, const char *text) {
    NSString *value;

    if (text == NULL) {
        return nil;
    }
    value = [NSString stringWithUTF8String:text];
    if (value == nil) {
        set_error(app, "Text must be valid UTF-8");
    }
    return value;
}

static void set_native_frame(cgui_widget *widget) {
    NSRect frame = NSMakeRect(
        widget->bounds.x,
        widget->window->height - widget->bounds.y - widget->bounds.height,
        widget->bounds.width,
        widget->bounds.height
    );
    [widget->native setFrame:frame];
}

static void layout_window(cgui_window *window) {
    cgui_widget *widget;
    int x = window->padding;
    int y = window->padding;
    int width = window->width - window->padding * 2;

    if (width < 1) {
        width = 1;
    }
    for (widget = window->first_widget; widget != NULL; widget = widget->next) {
        if (window->layout == CGUI_LAYOUT_VERTICAL) {
            widget->bounds.x = x;
            widget->bounds.y = y;
            widget->bounds.width = width;
            y += widget->bounds.height + window->spacing;
        }
        set_native_frame(widget);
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

static void release_widget_resources(cgui_widget *widget) {
    if (widget->kind == WIDGET_INPUT) {
        [(NSTextField *)widget->native setDelegate:nil];
    } else if (widget->kind == WIDGET_BUTTON) {
        [(NSButton *)widget->native setTarget:nil];
        [(NSButton *)widget->native setAction:NULL];
    }
    [widget->native removeFromSuperview];
    [widget->native autorelease];
    [widget->target autorelease];
    free(widget->text_cache);
    free(widget);
}

cgui_app *cgui_app_create(void) {
    @autoreleasepool {
        cgui_app *app = (cgui_app *)calloc(1, sizeof(*app));

        if (app == NULL) {
            return NULL;
        }
        app->application = [NSApplication sharedApplication];
        [app->application setActivationPolicy:NSApplicationActivationPolicyRegular];
        return app;
    }
}

void cgui_app_destroy(cgui_app *app) {
    @autoreleasepool {
        if (app == NULL) {
            return;
        }
        app->running = 0;
        while (app->first_window != NULL) {
            cgui_window_destroy(app->first_window);
        }
        free(app);
    }
}

const char *cgui_app_last_error(const cgui_app *app) {
    return app != NULL ? app->error : "Invalid application";
}

cgui_window *cgui_window_create(cgui_app *app, const char *title, int width, int height) {
    @autoreleasepool {
        cgui_window *window;
        NSString *native_title;
        NSWindowStyleMask style;

        if (app == NULL || title == NULL || width <= 0 || height <= 0) {
            set_error(app, "Invalid window arguments");
            return NULL;
        }
        native_title = to_nsstring(app, title);
        if (native_title == nil) {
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
        style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
            NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable;
        window->native = [[NSWindow alloc]
            initWithContentRect:NSMakeRect(0, 0, width, height)
            styleMask:style
            backing:NSBackingStoreBuffered
            defer:NO
        ];
        window->delegate = [[CGUIWindowDelegate alloc] init];
        if (window->native == nil || window->delegate == nil) {
            [window->native release];
            [window->delegate release];
            free(window);
            set_error(app, "Could not create the native window");
            return NULL;
        }
        window->delegate->owner = window;
        [window->native setTitle:native_title];
        [window->native setDelegate:window->delegate];
        [window->native setReleasedWhenClosed:NO];
        [window->native center];
        if (app->last_window != NULL) {
            app->last_window->next = window;
            window->previous = app->last_window;
        } else {
            app->first_window = window;
        }
        app->last_window = window;
        return window;
    }
}

static void finalize_window(cgui_window *window) {
    cgui_app *app = window->app;

    window->delegate->owner = NULL;
    [window->native setDelegate:nil];
    unlink_window(window);
    while (window->first_widget != NULL) {
        cgui_widget *widget = window->first_widget;
        unlink_widget(widget);
        release_widget_resources(widget);
    }
    [window->delegate autorelease];
    [window->native autorelease];
    free(window);
    if (app->running && app->first_window == NULL) {
        cgui_app_quit(app, app->exit_code);
    }
}

void cgui_window_destroy(cgui_window *window) {
    @autoreleasepool {
        if (window == NULL) {
            return;
        }
        [window->native setDelegate:nil];
        [window->native close];
        finalize_window(window);
    }
}

void cgui_window_show(cgui_window *window) {
    @autoreleasepool {
        if (window != NULL) {
            [window->native makeKeyAndOrderFront:nil];
            [window->app->application activateIgnoringOtherApps:YES];
        }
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
    @autoreleasepool {
        if (window == NULL) {
            return;
        }
        window->layout = layout;
        window->padding = padding > 0 ? padding : 0;
        window->spacing = spacing > 0 ? spacing : 0;
        layout_window(window);
    }
}

static cgui_widget *widget_create(
    cgui_window *window,
    cgui_widget_kind kind,
    cgui_rect bounds
) {
    cgui_widget *widget;

    if (window == NULL || bounds.width <= 0 || bounds.height <= 0) {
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
    return widget;
}

static int finish_widget_create(cgui_widget *widget) {
    cgui_window *window = widget->window;

    if (widget->native == nil || (widget->kind != WIDGET_LABEL && widget->target == nil)) {
        [widget->native release];
        [widget->target release];
        free(widget->text_cache);
        free(widget);
        set_error(window->app, "Could not create the native widget");
        return 0;
    }
    [[window->native contentView] addSubview:widget->native];
    if (window->last_widget != NULL) {
        window->last_widget->next = widget;
        widget->previous = window->last_widget;
    } else {
        window->first_widget = widget;
    }
    window->last_widget = widget;
    layout_window(window);
    return 1;
}

cgui_widget *cgui_label_create(cgui_window *window, const char *text, cgui_rect bounds) {
    @autoreleasepool {
        cgui_widget *label;
        NSString *value;
        NSTextField *native;

        if (window == NULL) {
            return NULL;
        }
        value = to_nsstring(window->app, text);
        if (value == nil) {
            return NULL;
        }
        label = widget_create(window, WIDGET_LABEL, bounds);
        if (label == NULL) {
            return NULL;
        }
        native = [[NSTextField alloc] initWithFrame:NSZeroRect];
        label->native = native;
        [native setStringValue:value];
        [native setEditable:NO];
        [native setSelectable:NO];
        [native setBordered:NO];
        [native setBezeled:NO];
        [native setDrawsBackground:NO];
        [native setFont:[NSFont systemFontOfSize:15]];
        if (!finish_widget_create(label)) {
            return NULL;
        }
        return label;
    }
}

cgui_widget *cgui_button_create(
    cgui_window *window,
    const char *text,
    cgui_rect bounds,
    cgui_button_callback callback,
    void *user_data
) {
    @autoreleasepool {
        cgui_widget *button;
        NSString *value;
        NSButton *native;
        CGUIButtonTarget *target;

        if (window == NULL) {
            return NULL;
        }
        value = to_nsstring(window->app, text);
        if (value == nil) {
            return NULL;
        }
        button = widget_create(window, WIDGET_BUTTON, bounds);
        if (button == NULL) {
            return NULL;
        }
        native = [[NSButton alloc] initWithFrame:NSZeroRect];
        target = [[CGUIButtonTarget alloc] init];
        button->native = native;
        button->target = target;
        button->click_callback = callback;
        button->click_user_data = user_data;
        if (native != nil && target != nil) {
            target->owner = button;
            [native setTitle:value];
            [native setButtonType:NSButtonTypeMomentaryPushIn];
            [native setBezelStyle:NSBezelStyleRounded];
            [native setTarget:target];
            [native setAction:@selector(clicked:)];
            [native setFont:[NSFont systemFontOfSize:14]];
        }
        if (!finish_widget_create(button)) {
            return NULL;
        }
        return button;
    }
}

cgui_widget *cgui_input_create(cgui_window *window, const char *placeholder, cgui_rect bounds) {
    @autoreleasepool {
        cgui_widget *input;
        NSString *value;
        NSTextField *native;
        CGUIInputTarget *target;

        if (window == NULL) {
            return NULL;
        }
        value = to_nsstring(window->app, placeholder != NULL ? placeholder : "");
        if (value == nil) {
            return NULL;
        }
        input = widget_create(window, WIDGET_INPUT, bounds);
        if (input == NULL) {
            return NULL;
        }
        native = [[NSTextField alloc] initWithFrame:NSZeroRect];
        target = [[CGUIInputTarget alloc] init];
        input->native = native;
        input->target = target;
        if (native != nil && target != nil) {
            target->owner = input;
            [native setPlaceholderString:value];
            [native setStringValue:@""];
            [native setBezeled:YES];
            [native setBezelStyle:NSTextFieldSquareBezel];
            [native setEditable:YES];
            [native setSelectable:YES];
            [native setDelegate:target];
            [native setFont:[NSFont systemFontOfSize:14]];
        }
        if (!finish_widget_create(input)) {
            return NULL;
        }
        return input;
    }
}

void cgui_widget_destroy(cgui_widget *widget) {
    @autoreleasepool {
        cgui_window *window;

        if (widget == NULL) {
            return;
        }
        window = widget->window;
        unlink_widget(widget);
        release_widget_resources(widget);
        layout_window(window);
    }
}

void cgui_widget_set_bounds(cgui_widget *widget, cgui_rect bounds) {
    @autoreleasepool {
        if (widget == NULL || bounds.width <= 0 || bounds.height <= 0) {
            return;
        }
        widget->bounds = bounds;
        set_native_frame(widget);
        layout_window(widget->window);
    }
}

const char *cgui_widget_text(cgui_widget *widget) {
    @autoreleasepool {
        NSString *value;
        const char *utf8;
        char *copy;

        if (widget == NULL) {
            return NULL;
        }
        if (widget->kind == WIDGET_BUTTON) {
            value = [(NSButton *)widget->native title];
        } else {
            value = [(NSTextField *)widget->native stringValue];
        }
        utf8 = [value UTF8String];
        copy = copy_string(utf8 != NULL ? utf8 : "");
        if (copy == NULL) {
            set_error(widget->window->app, "Not enough memory");
            return NULL;
        }
        free(widget->text_cache);
        widget->text_cache = copy;
        return widget->text_cache;
    }
}

int cgui_widget_set_text(cgui_widget *widget, const char *text) {
    @autoreleasepool {
        NSString *value;

        if (widget == NULL || text == NULL) {
            return -1;
        }
        value = to_nsstring(widget->window->app, text);
        if (value == nil) {
            return -1;
        }
        if (widget->kind == WIDGET_BUTTON) {
            [(NSButton *)widget->native setTitle:value];
        } else {
            [(NSTextField *)widget->native setStringValue:value];
        }
        free(widget->text_cache);
        widget->text_cache = NULL;
        return 0;
    }
}

void cgui_widget_set_enabled(cgui_widget *widget, int enabled) {
    @autoreleasepool {
        if (widget != NULL) {
            [(NSControl *)widget->native setEnabled:enabled != 0];
        }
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

int cgui_app_run(cgui_app *app) {
    @autoreleasepool {
        if (app == NULL) {
            return -1;
        }
        if (app->first_window == NULL) {
            return 0;
        }
        app->running = 1;
        app->exit_code = 0;
        [app->application activateIgnoringOtherApps:YES];
        [app->application run];
        app->running = 0;
        return app->exit_code;
    }
}

void cgui_app_quit(cgui_app *app, int exit_code) {
    @autoreleasepool {
        if (app != NULL) {
            app->exit_code = exit_code;
            if (app->running) {
                NSEvent *event = [NSEvent
                    otherEventWithType:NSEventTypeApplicationDefined
                    location:NSMakePoint(0, 0)
                    modifierFlags:0
                    timestamp:0
                    windowNumber:0
                    context:nil
                    subtype:0
                    data1:0
                    data2:0
                ];
                app->running = 0;
                [app->application stop:nil];
                [app->application postEvent:event atStart:YES];
            }
        }
    }
}

@implementation CGUIWindowDelegate

- (BOOL)windowShouldClose:(NSWindow *)sender {
    cgui_window *window = owner;
    (void)sender;
    if (window != NULL && window->close_callback != NULL) {
        window->close_callback(window, window->close_user_data);
    }
    return YES;
}

- (void)windowWillClose:(NSNotification *)notification {
    cgui_window *window = owner;
    (void)notification;
    owner = NULL;
    if (window != NULL) {
        finalize_window(window);
    }
}

- (void)windowDidResize:(NSNotification *)notification {
    cgui_window *window = owner;
    (void)notification;
    if (window != NULL) {
        NSSize size = [[window->native contentView] frame].size;
        window->width = (int)size.width;
        window->height = (int)size.height;
        layout_window(window);
    }
}

@end

@implementation CGUIButtonTarget

- (void)clicked:(id)sender {
    cgui_widget *button = owner;
    (void)sender;
    if (button != NULL && button->click_callback != NULL) {
        button->click_callback(button, button->click_user_data);
    }
}

@end

@implementation CGUIInputTarget

- (void)controlTextDidChange:(NSNotification *)notification {
    cgui_widget *input = owner;
    (void)notification;
    if (input != NULL && input->change_callback != NULL) {
        input->change_callback(input, input->change_user_data);
    }
}

@end

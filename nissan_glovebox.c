#include <furi.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/scene_manager.h>
#include <gui/modules/widget.h>
#include <gui/modules/submenu.h>
#include <gui/modules/text_input.h>
#include <storage/storage.h>
#include <notification/notification_messages.h>
#include <toolbox/path.h>
#include <ctype.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

typedef enum {
    NissanGloveBoxMainMenuScene,
    NissanGloveBoxCodeInputScene,
    NissanGloveBoxResultScene,
    NissanGloveBoxAboutScene,
    NissanGloveBoxSceneCount,
} NissanGloveBoxScene;

typedef enum {
    NissanGloveBoxSubmenuView,
    NissanGloveBoxResultView,
    NissanGloveBoxAboutView,
    NissanGloveBoxTextInputView,
} NissanGloveBoxView;

typedef struct NissanGloveBoxApp {
    SceneManager* scene_manager;
    ViewDispatcher* view_dispatcher;
    Submenu* submenu;
    Widget* widget_result;
    Widget* widget_about;
    TextInput* text_input;
    char* code;
    uint8_t code_size;
    bool saved;
} NissanGloveBoxApp;

typedef enum {
    NissanGloveBoxMainMenuSceneCodeInput,
    NissanGloveBoxMainMenuSceneAbout,
} NissanGloveBoxMainMenuSceneIndex;

typedef enum {
    NissanGloveBoxMainMenuSceneCodeInputEvent,
    NissanGloveBoxMainMenuSceneAboutEvent,
} NissanGloveBoxMainMenuEvent;

typedef enum {
    NissanGloveBoxCodeInputSceneSaveEvent,
} NissanGloveBoxCodeInputEvent;

typedef enum {
    NissanGloveBoxResultSceneSaveEvent,
} NissanGloveBoxResultEvent;

static uint32_t hex_to_uint(const char* str, size_t len) {
    uint32_t result = 0;
    for(size_t i = 0; i < len; i++) {
        char c = str[i];
        result <<= 4;
        if(c >= '0' && c <= '9') {
            result |= (uint32_t)(c - '0');
        } else if(c >= 'A' && c <= 'F') {
            result |= (uint32_t)(c - 'A' + 10);
        } else if(c >= 'a' && c <= 'f') {
            result |= (uint32_t)(c - 'a' + 10);
        }
    }
    return result;
}

static bool is_valid_hex_code(const char* code) {
    if(strlen(code) != 12) return false;
    for(int i = 0; i < 12; i++) {
        if(!isxdigit((unsigned char)code[i])) return false;
    }
    return true;
}

static void calculate_pin(const char* code, char* out, size_t out_size) {
    uint32_t a = hex_to_uint(code, 6);
    uint32_t b = hex_to_uint(code + 6, 6);

    uint32_t p1 = (b ^ 0x033333) & 0xFFFFFF;
    uint32_t raw = a * 4;
    uint32_t p2 = ((raw & 0xFFFFFF) + (raw >> 24)) & 0xFFFFFF;
    p2 ^= 0x589C1C;
    p2 &= 0xFFFFFF;

    snprintf(out, out_size, "%06lX%06lX", (unsigned long)p1, (unsigned long)p2);
}

static void nissan_glovebox_text_input_callback(void* context);
static bool nissan_glovebox_result_input_callback(InputEvent* event, void* context);
static bool nissan_glovebox_custom_callback(void* context, uint32_t custom_event);
static bool nissan_glovebox_back_event_callback(void* context);

static void nissan_glovebox_menu_callback(void* context, uint32_t index) {
    NissanGloveBoxApp* app = context;
    switch(index) {
    case NissanGloveBoxMainMenuSceneCodeInput:
        scene_manager_handle_custom_event(
            app->scene_manager, NissanGloveBoxMainMenuSceneCodeInputEvent);
        break;
    case NissanGloveBoxMainMenuSceneAbout:
        scene_manager_handle_custom_event(
            app->scene_manager, NissanGloveBoxMainMenuSceneAboutEvent);
        break;
    }
}

void nissan_glovebox_main_menu_scene_on_enter(void* context) {
    NissanGloveBoxApp* app = context;
    submenu_reset(app->submenu);
    submenu_set_header(app->submenu, "Nissan GBox");
    submenu_add_item(
        app->submenu,
        "Glovebox code",
        NissanGloveBoxMainMenuSceneCodeInput,
        nissan_glovebox_menu_callback,
        app);
    submenu_add_item(
        app->submenu,
        "About",
        NissanGloveBoxMainMenuSceneAbout,
        nissan_glovebox_menu_callback,
        app);
    view_dispatcher_switch_to_view(app->view_dispatcher, NissanGloveBoxSubmenuView);
}

bool nissan_glovebox_main_menu_scene_on_event(void* context, SceneManagerEvent event) {
    NissanGloveBoxApp* app = context;
    bool consumed = false;
    if(event.type == SceneManagerEventTypeCustom) {
        if(event.event == NissanGloveBoxMainMenuSceneCodeInputEvent) {
            scene_manager_next_scene(app->scene_manager, NissanGloveBoxCodeInputScene);
            consumed = true;
        } else if(event.event == NissanGloveBoxMainMenuSceneAboutEvent) {
            scene_manager_next_scene(app->scene_manager, NissanGloveBoxAboutScene);
            consumed = true;
        }
    }
    return consumed;
}

void nissan_glovebox_main_menu_scene_on_exit(void* context) {
    NissanGloveBoxApp* app = context;
    submenu_reset(app->submenu);
}

static void nissan_glovebox_text_input_callback(void* context) {
    NissanGloveBoxApp* app = context;

    if(strlen(app->code) > 12) {
        app->code[12] = '\0';
    }

    for(int i = 0; app->code[i] != '\0'; i++) {
        app->code[i] = toupper((unsigned char)app->code[i]);
    }

    scene_manager_handle_custom_event(app->scene_manager, NissanGloveBoxCodeInputSceneSaveEvent);
}

void nissan_glovebox_code_input_scene_on_enter(void* context) {
    NissanGloveBoxApp* app = context;
    bool clear_text = true;
    text_input_reset(app->text_input);
    text_input_set_header_text(app->text_input, "Code from glove box");

    text_input_set_result_callback(
        app->text_input,
        nissan_glovebox_text_input_callback,
        app,
        app->code,
        app->code_size,
        clear_text);

    app->code[12] = '\0';
    view_dispatcher_switch_to_view(app->view_dispatcher, NissanGloveBoxTextInputView);
}

bool nissan_glovebox_code_input_scene_on_event(void* context, SceneManagerEvent event) {
    NissanGloveBoxApp* app = context;
    bool consumed = false;
    if(event.type == SceneManagerEventTypeCustom &&
       event.event == NissanGloveBoxCodeInputSceneSaveEvent) {
        scene_manager_next_scene(app->scene_manager, NissanGloveBoxResultScene);
        consumed = true;
    }
    return consumed;
}

void nissan_glovebox_code_input_scene_on_exit(void* context) {
    UNUSED(context);
}

static void nissan_glovebox_save_result(NissanGloveBoxApp* app) {
    if(app->saved) return;
    if(!is_valid_hex_code(app->code)) return;

    char pin[13];
    calculate_pin(app->code, pin, sizeof(pin));

    Storage* storage = furi_record_open(RECORD_STORAGE);
    const char* file_path = APP_DATA_PATH("results.txt");

    FuriString* dir_path = furi_string_alloc();
    path_extract_dirname(file_path, dir_path);
    storage_common_mkdir(storage, furi_string_get_cstr(dir_path));
    furi_string_free(dir_path);

    File* file = storage_file_alloc(storage);
    if(storage_file_open(file, file_path, FSAM_WRITE, FSOM_OPEN_APPEND)) {
        FuriString* line = furi_string_alloc();
        furi_string_printf(line, "Code: %s, PIN: %s\n", app->code, pin);
        storage_file_write(file, furi_string_get_cstr(line), furi_string_size(line));
        furi_string_free(line);
        storage_file_close(file);
    }
    storage_file_free(file);
    furi_record_close(RECORD_STORAGE);

    app->saved = true;

    NotificationApp* notification = furi_record_open(RECORD_NOTIFICATION);
    notification_message(notification, &sequence_success);
    furi_record_close(RECORD_NOTIFICATION);
}

static bool nissan_glovebox_result_input_callback(InputEvent* event, void* context) {
    NissanGloveBoxApp* app = context;
    if(event->type == InputTypeShort && event->key == InputKeyOk) {
        scene_manager_handle_custom_event(app->scene_manager, NissanGloveBoxResultSceneSaveEvent);
        return true;
    }
    return false;
}

void nissan_glovebox_result_scene_on_enter(void* context) {
    NissanGloveBoxApp* app = context;
    app->saved = false;

    widget_reset(app->widget_result);
    FuriString* message = furi_string_alloc();

    if(strlen(app->code) != 12) {
        furi_string_printf(message, "Need 12 chars\n(0-9 A-F)");
    } else if(!is_valid_hex_code(app->code)) {
        furi_string_printf(message, "Bad characters");
    } else {
        char pin[13];
        calculate_pin(app->code, pin, sizeof(pin));
        furi_string_printf(message, "Code: %s\nPIN:  %s", app->code, pin);
    }

    widget_add_string_multiline_element(
        app->widget_result,
        5,
        30,
        AlignLeft,
        AlignCenter,
        FontSecondary,
        furi_string_get_cstr(message));
    furi_string_free(message);

    View* widget_view = widget_get_view(app->widget_result);
    view_set_input_callback(widget_view, nissan_glovebox_result_input_callback);
    view_set_context(widget_view, app);

    view_dispatcher_switch_to_view(app->view_dispatcher, NissanGloveBoxResultView);
}

bool nissan_glovebox_result_scene_on_event(void* context, SceneManagerEvent event) {
    NissanGloveBoxApp* app = context;
    bool consumed = false;
    if(event.type == SceneManagerEventTypeCustom &&
       event.event == NissanGloveBoxResultSceneSaveEvent) {
        nissan_glovebox_save_result(app);
        consumed = true;
    }
    return consumed;
}

void nissan_glovebox_result_scene_on_exit(void* context) {
    NissanGloveBoxApp* app = context;
    widget_reset(app->widget_result);
}

void nissan_glovebox_about_scene_on_enter(void* context) {
    NissanGloveBoxApp* app = context;
    widget_reset(app->widget_about);

    widget_add_text_scroll_element(
        app->widget_about,
        0,
        0,
        128,
        64,
        "Nissan GBox v1.0\n"
        "\n"
        "Nissan-Renault B platform\n"
        "Pin from 12-hex glove box\n"
        "label\n"
        "\n"
        "1. Enter code from\n"
        "   glove box sticker\n"
        "2. PIN shown on screen\n"
        "3. OK = save to file\n"
        "\n"
        "Educational use only.\n"
        "\n"
        "www.github.com/evillero\n");

    view_dispatcher_switch_to_view(app->view_dispatcher, NissanGloveBoxAboutView);
}

bool nissan_glovebox_about_scene_on_event(void* context, SceneManagerEvent event) {
    UNUSED(context);
    UNUSED(event);
    return false;
}

void nissan_glovebox_about_scene_on_exit(void* context) {
    NissanGloveBoxApp* app = context;
    widget_reset(app->widget_about);
}

void (*const nissan_glovebox_scene_on_enter_handlers[])(void*) = {
    nissan_glovebox_main_menu_scene_on_enter,
    nissan_glovebox_code_input_scene_on_enter,
    nissan_glovebox_result_scene_on_enter,
    nissan_glovebox_about_scene_on_enter,
};

bool (*const nissan_glovebox_scene_on_event_handlers[])(void*, SceneManagerEvent) = {
    nissan_glovebox_main_menu_scene_on_event,
    nissan_glovebox_code_input_scene_on_event,
    nissan_glovebox_result_scene_on_event,
    nissan_glovebox_about_scene_on_event,
};

void (*const nissan_glovebox_scene_on_exit_handlers[])(void*) = {
    nissan_glovebox_main_menu_scene_on_exit,
    nissan_glovebox_code_input_scene_on_exit,
    nissan_glovebox_result_scene_on_exit,
    nissan_glovebox_about_scene_on_exit,
};

static const SceneManagerHandlers nissan_glovebox_scene_manager_handlers = {
    .on_enter_handlers = nissan_glovebox_scene_on_enter_handlers,
    .on_event_handlers = nissan_glovebox_scene_on_event_handlers,
    .on_exit_handlers = nissan_glovebox_scene_on_exit_handlers,
    .scene_num = NissanGloveBoxSceneCount,
};

static bool nissan_glovebox_custom_callback(void* context, uint32_t custom_event) {
    furi_assert(context);
    NissanGloveBoxApp* app = context;
    return scene_manager_handle_custom_event(app->scene_manager, custom_event);
}

static bool nissan_glovebox_back_event_callback(void* context) {
    furi_assert(context);
    NissanGloveBoxApp* app = context;
    return scene_manager_handle_back_event(app->scene_manager);
}

static NissanGloveBoxApp* nissan_glovebox_app_alloc() {
    NissanGloveBoxApp* app = malloc(sizeof(NissanGloveBoxApp));
    app->code_size = 13;
    app->code = malloc(app->code_size);
    app->code[0] = '\0';
    app->saved = false;

    app->scene_manager = scene_manager_alloc(&nissan_glovebox_scene_manager_handlers, app);
    app->view_dispatcher = view_dispatcher_alloc();

    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_custom_event_callback(
        app->view_dispatcher, nissan_glovebox_custom_callback);
    view_dispatcher_set_navigation_event_callback(
        app->view_dispatcher, nissan_glovebox_back_event_callback);

    app->submenu = submenu_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher, NissanGloveBoxSubmenuView, submenu_get_view(app->submenu));

    app->widget_result = widget_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher, NissanGloveBoxResultView, widget_get_view(app->widget_result));

    app->widget_about = widget_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher, NissanGloveBoxAboutView, widget_get_view(app->widget_about));

    app->text_input = text_input_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher, NissanGloveBoxTextInputView, text_input_get_view(app->text_input));

    return app;
}

static void nissan_glovebox_app_free(NissanGloveBoxApp* app) {
    furi_assert(app);
    view_dispatcher_remove_view(app->view_dispatcher, NissanGloveBoxSubmenuView);
    view_dispatcher_remove_view(app->view_dispatcher, NissanGloveBoxResultView);
    view_dispatcher_remove_view(app->view_dispatcher, NissanGloveBoxAboutView);
    view_dispatcher_remove_view(app->view_dispatcher, NissanGloveBoxTextInputView);
    scene_manager_free(app->scene_manager);
    view_dispatcher_free(app->view_dispatcher);
    submenu_free(app->submenu);
    widget_free(app->widget_result);
    widget_free(app->widget_about);
    text_input_free(app->text_input);
    free(app->code);
    free(app);
}

int32_t nissan_glovebox_app(void* p) {
    UNUSED(p);
    NissanGloveBoxApp* app = nissan_glovebox_app_alloc();

    Gui* gui = furi_record_open(RECORD_GUI);
    view_dispatcher_attach_to_gui(app->view_dispatcher, gui, ViewDispatcherTypeFullscreen);
    scene_manager_next_scene(app->scene_manager, NissanGloveBoxMainMenuScene);
    view_dispatcher_run(app->view_dispatcher);

    nissan_glovebox_app_free(app);
    return 0;
}

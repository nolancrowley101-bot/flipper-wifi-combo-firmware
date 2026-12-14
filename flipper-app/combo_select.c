/*
  WiFi Combo Select
  A small companion app for the Flipper Zero that picks which firmware the
  WiFi Dev Board boots into (ESP32 Marauder / FlipperHTTP / WoL), without
  typing into a terminal app. Talks to the dev board's "Combo Selector" over
  the same UART0 pins (GPIO43 TX / GPIO44 RX) the generic UART Terminal app
  uses, at 115200 8N1.

  Protocol (see selector/selector.ino in this repo):
    - Sending the line "+++MENU+++" makes whichever firmware is currently
      running jump back to the selector menu.
    - Once at the selector menu, sending "1", "2" or "3" boots Marauder,
      FlipperHTTP or WoL respectively.
*/

#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <gui/view.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <stdio.h>
#include <string.h>

#define TAG "ComboSelect"
#define UART_CH (FuriHalSerialIdUsart)
#define BAUDRATE (115200)
#define RX_BUF_SIZE (512)
#define LOG_MAX_LINES 5
#define LOG_LINE_LEN 28

typedef enum {
    WorkerEvtStop = (1 << 0),
    WorkerEvtRxDone = (1 << 1),
} WorkerEvtFlags;

typedef enum {
    ViewSubmenu,
    ViewStatus,
} AppView;

typedef struct {
    char lines[LOG_MAX_LINES][LOG_LINE_LEN];
    size_t line_count;
} StatusModel;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    Submenu* submenu;
    View* status_view;

    FuriHalSerialHandle* serial;
    FuriStreamBuffer* stream;
    FuriThread* rx_thread;
    FuriThreadId rx_thread_id;
    FuriTimer* step_timer;

    int pending_target; // -1 = none, 0..2 = firmware slot, 3 = menu-only
    AppView current_view;
} ComboSelectApp;

static const char* const kSlotNames[] = {
    "ESP32 Marauder",
    "FlipperHTTP",
    "WoL (wol-flipper)",
};

// ---- status view model helpers ----------------------------------------

static void status_add_line(ComboSelectApp* app, const char* text) {
    with_view_model(
        app->status_view,
        StatusModel * model,
        {
            if(model->line_count >= LOG_MAX_LINES) {
                for(size_t i = 1; i < LOG_MAX_LINES; i++) {
                    memcpy(model->lines[i - 1], model->lines[i], LOG_LINE_LEN);
                }
                model->line_count = LOG_MAX_LINES - 1;
            }
            strncpy(model->lines[model->line_count], text, LOG_LINE_LEN - 1);
            model->lines[model->line_count][LOG_LINE_LEN - 1] = '\0';
            model->line_count++;
        },
        true);
}

static void status_clear(ComboSelectApp* app) {
    with_view_model(
        app->status_view,
        StatusModel * model,
        { model->line_count = 0; },
        true);
}

static void status_draw_callback(Canvas* canvas, void* model_ptr) {
    StatusModel* model = model_ptr;
    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 10, "WiFi Combo Select");
    canvas_set_font(canvas, FontSecondary);
    int y = 22;
    for(size_t i = 0; i < model->line_count; i++) {
        canvas_draw_str(canvas, 2, y, model->lines[i]);
        y += 10;
    }
    canvas_draw_str(canvas, 2, 63, "Back: menu");
}

// ---- UART --------------------------------------------------------------

static void uart_rx_callback(FuriHalSerialHandle* handle, FuriHalSerialRxEvent event, void* context) {
    ComboSelectApp* app = context;
    if(event == FuriHalSerialRxEventData) {
        while(furi_hal_serial_async_rx_available(handle)) {
            uint8_t data = furi_hal_serial_async_rx(handle);
            furi_stream_buffer_send(app->stream, &data, 1, 0);
        }
        furi_thread_flags_set(app->rx_thread_id, WorkerEvtRxDone);
    }
}

static int32_t uart_worker(void* context) {
    ComboSelectApp* app = context;
    char line[LOG_LINE_LEN];
    size_t pos = 0;

    while(1) {
        uint32_t events =
            furi_thread_flags_wait(WorkerEvtStop | WorkerEvtRxDone, FuriFlagWaitAny, FuriWaitForever);
        if(events & WorkerEvtStop) break;
        if(events & WorkerEvtRxDone) {
            uint8_t chunk[64];
            size_t received;
            while((received = furi_stream_buffer_receive(app->stream, chunk, sizeof(chunk), 0)) > 0) {
                for(size_t i = 0; i < received; i++) {
                    char c = (char)chunk[i];
                    if(c == '\r') continue;
                    if(c == '\n') {
                        line[pos] = '\0';
                        if(pos > 0) status_add_line(app, line);
                        pos = 0;
                    } else if(pos < LOG_LINE_LEN - 1) {
                        line[pos++] = c;
                    }
                }
            }
        }
    }
    return 0;
}

static bool uart_start(ComboSelectApp* app) {
    if(app->serial) return true;

    if(furi_hal_serial_control_is_busy(UART_CH)) {
        status_add_line(app, "UART busy (in use)");
        return false;
    }

    app->stream = furi_stream_buffer_alloc(RX_BUF_SIZE, 1);

    app->rx_thread = furi_thread_alloc();
    furi_thread_set_name(app->rx_thread, "ComboSelectRx");
    furi_thread_set_stack_size(app->rx_thread, 1024);
    furi_thread_set_context(app->rx_thread, app);
    furi_thread_set_callback(app->rx_thread, uart_worker);
    furi_thread_start(app->rx_thread);
    app->rx_thread_id = furi_thread_get_id(app->rx_thread);

    app->serial = furi_hal_serial_control_acquire(UART_CH);
    if(!app->serial) {
        status_add_line(app, "Failed to open UART");
        furi_thread_flags_set(app->rx_thread_id, WorkerEvtStop);
        furi_thread_join(app->rx_thread);
        furi_thread_free(app->rx_thread);
        app->rx_thread = NULL;
        furi_stream_buffer_free(app->stream);
        app->stream = NULL;
        return false;
    }

    furi_hal_serial_init(app->serial, BAUDRATE);
    furi_hal_serial_enable_direction(app->serial, FuriHalSerialDirectionRx);
    furi_hal_serial_async_rx_start(app->serial, uart_rx_callback, app, false);
    furi_hal_serial_tx_wait_complete(app->serial);

    return true;
}

static void uart_stop(ComboSelectApp* app) {
    if(!app->serial) return;
    furi_hal_serial_async_rx_stop(app->serial);
    furi_hal_serial_disable_direction(app->serial, FuriHalSerialDirectionRx);
    furi_hal_serial_control_release(app->serial);
    furi_hal_serial_deinit(app->serial);
    app->serial = NULL;

    furi_thread_flags_set(app->rx_thread_id, WorkerEvtStop);
    furi_thread_join(app->rx_thread);
    furi_thread_free(app->rx_thread);
    app->rx_thread = NULL;

    furi_stream_buffer_free(app->stream);
    app->stream = NULL;
}

static void uart_send_line(ComboSelectApp* app, const char* text) {
    char buf[40];
    int len = snprintf(buf, sizeof(buf), "%s\n", text);
    if(len > 0) {
        furi_hal_serial_tx(app->serial, (const uint8_t*)buf, (size_t)len);
        furi_hal_serial_tx_wait_complete(app->serial);
    }
}

// ---- switch sequence -----------------------------------------------------

static void step_timer_callback(void* context) {
    ComboSelectApp* app = context;
    if(app->pending_target >= 0 && app->pending_target <= 2) {
        char key[2] = {(char)('1' + app->pending_target), '\0'};
        uart_send_line(app, key);
        char msg[LOG_LINE_LEN];
        snprintf(msg, sizeof(msg), "-> %s", kSlotNames[app->pending_target]);
        status_add_line(app, msg);
        status_add_line(app, "Rebooting into it now...");
    } else {
        status_add_line(app, "At board menu. Pick above");
        status_add_line(app, "or use UART Terminal.");
    }
    app->pending_target = -1;
}

static void combo_select_start(ComboSelectApp* app, int target) {
    app->pending_target = target;
    status_clear(app);
    status_add_line(app, "Connecting to dev board...");
    app->current_view = ViewStatus;
    view_dispatcher_switch_to_view(app->view_dispatcher, ViewStatus);

    if(!uart_start(app)) return;

    uart_send_line(app, "+++MENU+++");
    status_add_line(app, "Returning to board menu...");
    furi_timer_start(app->step_timer, furi_ms_to_ticks(1800));
}

// ---- submenu -------------------------------------------------------------

static void submenu_callback(void* context, uint32_t index) {
    ComboSelectApp* app = context;
    combo_select_start(app, (int)index);
}

static bool navigation_callback(void* context) {
    ComboSelectApp* app = context;
    // Back button: from the status screen, return to the menu instead of
    // exiting the app; from the menu, exit the app.
    if(app->current_view == ViewStatus) {
        app->current_view = ViewSubmenu;
        view_dispatcher_switch_to_view(app->view_dispatcher, ViewSubmenu);
    } else {
        view_dispatcher_stop(app->view_dispatcher);
    }
    return true;
}

// ---- lifecycle -------------------------------------------------------------

static ComboSelectApp* combo_select_app_alloc(void) {
    ComboSelectApp* app = malloc(sizeof(ComboSelectApp));
    memset(app, 0, sizeof(ComboSelectApp));
    app->pending_target = -1;

    app->gui = furi_record_open(RECORD_GUI);
    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);

    app->submenu = submenu_alloc();
    submenu_set_header(app->submenu, "WiFi Combo Select");
    submenu_add_item(app->submenu, "-> ESP32 Marauder", 0, submenu_callback, app);
    submenu_add_item(app->submenu, "-> FlipperHTTP", 1, submenu_callback, app);
    submenu_add_item(app->submenu, "-> WoL (wol-flipper)", 2, submenu_callback, app);
    submenu_add_item(app->submenu, "Return to board menu", 3, submenu_callback, app);
    view_dispatcher_add_view(app->view_dispatcher, ViewSubmenu, submenu_get_view(app->submenu));

    app->status_view = view_alloc();
    view_allocate_model(app->status_view, ViewModelTypeLocking, sizeof(StatusModel));
    view_set_draw_callback(app->status_view, status_draw_callback);
    view_dispatcher_add_view(app->view_dispatcher, ViewStatus, app->status_view);

    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, navigation_callback);

    app->step_timer = furi_timer_alloc(step_timer_callback, FuriTimerTypeOnce, app);

    app->current_view = ViewSubmenu;
    view_dispatcher_switch_to_view(app->view_dispatcher, ViewSubmenu);

    return app;
}

static void combo_select_app_free(ComboSelectApp* app) {
    if(app->serial) uart_stop(app);
    furi_timer_free(app->step_timer);

    view_dispatcher_remove_view(app->view_dispatcher, ViewStatus);
    view_dispatcher_remove_view(app->view_dispatcher, ViewSubmenu);
    view_free(app->status_view);
    submenu_free(app->submenu);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_GUI);

    free(app);
}

int32_t combo_select_app(void* p) {
    UNUSED(p);
    ComboSelectApp* app = combo_select_app_alloc();
    view_dispatcher_run(app->view_dispatcher);
    combo_select_app_free(app);
    return 0;
}

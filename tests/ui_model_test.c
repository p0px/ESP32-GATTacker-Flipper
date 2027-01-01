/* Native behavioral checks run the production input/model code with hardware I/O disabled. */
#include "app.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/replay_file.h"
#include "core/capture_name.h"

static uint32_t tick = 1000;
static char sent[700];
static unsigned file_at;
static unsigned file_open_count;
static const char *file_data="{}";
static unsigned file_size=2;
static unsigned capture_toggles;
static char drawn[64][256];
static const char *browser_choice;

void canvas_clear(Canvas *canvas) {
  (void)canvas;
  memset(drawn, 0, sizeof(drawn));
}
void canvas_draw_str(Canvas *canvas, int x, int y, const char *text) {
  (void)canvas;
  assert(x >= 0 && x < 128 && y >= 0 && y < 64);
  assert(strlen(drawn[y]) + strlen(text) + 2 <= sizeof(drawn[y]));
  strcat(drawn[y], text);
  strcat(drawn[y], " ");
}
unsigned canvas_string_width(Canvas *canvas, const char *text) {
  (void)canvas;
  return strlen(text) * 5;
}
FuriString *furi_string_alloc_set(const char *path) {
  static FuriString string;
  snprintf(string.value, sizeof(string.value), "%s", path);
  return &string;
}
bool dialog_file_browser_show(DialogsApp *dialogs, FuriString *path, FuriString *start,
                              DialogsFileBrowserOptions *options) {
  (void)dialogs; (void)start; (void)options;
  if (!browser_choice) return false;
  snprintf(path->value, sizeof(path->value), "%s", browser_choice);
  return true;
}
void app_serial_pause_browser(App *app) { (void)app; }
void app_serial_resume_browser(App *app) { (void)app; }
File *storage_file_alloc(Storage *s) { (void)s; return &file_at; }
void storage_file_free(File *f) { (void)f; }
bool storage_file_open(File *f, const char *p, int m, int flags) {
  file_open_count++;
  (void)f; (void)p; (void)m; (void)flags; file_at=0; return true;
}
bool storage_file_close(File *f) { (void)f; return true; }
uint64_t storage_file_size(File *f) { (void)f; return file_size; }
uint16_t storage_file_read(File *f, void *b, uint16_t n) {
  (void)f;
  if (n > file_size - file_at) n = file_size - file_at;
  memcpy(b,file_data+file_at,n); file_at+=n; return n;
}
uint32_t furi_hal_random_get(void) { return 0x12345678; }
void app_capture_remote(App *app, WireKind kind, char **fields, size_t count) {
  (void)app; (void)kind; (void)fields; (void)count;
}
void app_export_receive(App *app, WireKind kind, char **fields, size_t count) {
  (void)app; (void)kind; (void)fields; (void)count;
}
uint32_t furi_get_tick(void) { return tick; }
uint32_t furi_ms_to_ticks(uint32_t milliseconds) { return milliseconds; }
uint16_t app_command(App *app, const char *text) {
  snprintf(sent, sizeof(sent), "%s", text);
  return ++app->next_id;
}
void app_capture_receive(App *app, WireKind kind, uint16_t id, char **f, size_t count) {
  (void)app; (void)kind; (void)id; (void)f; (void)count;
}
void app_capture_toggle(App *app) {
  capture_toggles++;
  if (app->recording) app->capture_stopping = true;
}
void app_serial_close(App *app) { (void)app; }
bool app_serial_open(App *app) { (void)app; return true; }

static void press(App *app, InputKey key) {
  InputEvent input = {.type = InputTypeShort, .key = key};
  app_handle(app, &input);
}

static void test_detail_navigation(void) {
  App app = {.screen = ScreenTargetInfo, .page_count = 2, .device_count = 13};
  snprintf(app.devices[12].mac, sizeof(app.devices[12].mac), "02:00:00:00:00:12");
  app.selected_device = app.devices[12];
  press(&app, InputKeyDown);
  press(&app, InputKeyDown);
  assert(app.page == 1);
  press(&app, InputKeyUp);
  press(&app, InputKeyUp);
  assert(app.page == 0);
  press(&app, InputKeyBack);
  assert(app.screen == ScreenTarget && app.selected == 3);
  press(&app, InputKeyBack);
  assert(app.screen == ScreenDevices && app.selected == 12);
}

static void test_home_preserves_action_when_session_appears(void) {
  App app = {.screen = ScreenHome};
  assert(app_rows(&app) == 6);
  press(&app, InputKeyUp);
  press(&app, InputKeyOk);
  assert(app.screen == ScreenAbout);
  press(&app, InputKeyBack);
  press(&app, InputKeyUp);
  app_receive(&app, WireEvent, 0, "status\t7\t1\t0\t0\t0\t0\thits:0");
  assert(app_rows(&app) == 7);
  press(&app, InputKeyOk);
  assert(app.screen == ScreenSettings);
  press(&app, InputKeyBack);
  app_receive(&app, WireEvent, 0, "target\t02:00:00:00:00:12");
  app_receive(&app, WireEvent, 0, "target\t");
  app_receive(&app, WireEvent, 0, "status\t0\t0\t0\t0\t0\t0\thits:0");
  assert(!app_session_active(&app) && app_rows(&app) == 7);
  press(&app, InputKeyOk);
  assert(app.screen == ScreenSettings);
  app_home_select(&app, HomeSession);
  press(&app, InputKeyOk);
  assert(app.screen == ScreenSession && app_rows(&app) == 5);
  press(&app, InputKeyUp);
  sent[0] = 0;
  press(&app, InputKeyOk);
  assert(app.screen == ScreenTarget && !sent[0]);
  assert(!strcmp(app.selected_device.mac, "02:00:00:00:00:12"));
  press(&app, InputKeyBack);
  assert(app.screen == ScreenSession && app.selected == 4);
}

static void test_notice_does_not_activate_underlying_button(void) {
  App app = {.screen = ScreenTarget, .online = true};
  app_notice(&app, "Board busy");
  press(&app, InputKeyOk);
  assert(!app.notice && app.screen == ScreenTarget && !app.active_mac[0]);
}

static void test_successful_reply_preserves_notice(void) {
  App app = {.screen = ScreenDevices, .online = true, .pending_id = 17, .notice = true};
  snprintf(app.message, sizeof(app.message), "No reply from board");
  app_receive(&app, WireReply, 17, "ok\taccepted");
  assert(!app.pending_id && app.notice);
  assert(!strcmp(app.message, "No reply from board"));
  press(&app, InputKeyOk);
  assert(!app.notice && app.screen == ScreenDevices);
}

static void test_hooks_are_read_only_from_every_entry(void) {
  const Screen screens[] = {ScreenHome, ScreenTarget, ScreenSession};
  const unsigned selections[] = {2, 2, 3};
  for (unsigned i = 0; i < 3; i++) {
    App app = {.screen = screens[i], .selected = selections[i], .browser_hooks = true};
    sent[0] = 0;
    press(&app, InputKeyOk);
    assert(app.screen == ScreenHooks);
    press(&app, InputKeyDown);
    press(&app, InputKeyRight);
    press(&app, InputKeyOk);
    assert(app.screen == ScreenHooks && app.browser_hooks && !sent[0]);
    press(&app, InputKeyBack);
    assert(app.screen == screens[i] && app.selected == selections[i]);
  }
}

static void test_scan_results_sort_after_indexed_stream(void) {
  App app = {.screen = ScreenDevices, .results_id = 40};
  app_receive(&app, WireEvent, 0, "device\t1\t22:22:22:22:22:22\t-40\tStrong");
  app_receive(&app, WireEvent, 0, "device\t0\t11:11:11:11:11:11\t-90\tWeak");
  press(&app, InputKeyDown);
  press(&app, InputKeyOk);
  assert(app.screen == ScreenDevices && app.selected == 0 && !app.selected_device.mac[0]);
  app_receive(&app, WireEvent, 0, "device\t2\t33:33:33:33:33:33\t-65\tMiddle");
  app_receive(&app, WireEvent, 0, "device\t3\t44:44:44:44:44:44\t-40\tEqual");
  app_receive(&app, WireReply, 40, "ok\tdone");
  assert(app.results_loaded && app.device_count == 4 && !app.results_id);
  assert(!strcmp(app.devices[0].name, "Strong") && app.devices[0].rssi == -40);
  assert(!strcmp(app.devices[1].name, "Equal") && app.devices[1].rssi == -40);
  assert(!strcmp(app.devices[2].name, "Middle") && app.devices[2].rssi == -65);
  assert(!strcmp(app.devices[3].name, "Weak") && app.devices[3].rssi == -90);
  press(&app, InputKeyOk);
  assert(!strcmp(app.selected_device.mac, "22:22:22:22:22:22"));
  app_home_select(&app, HomeScan);
  press(&app, InputKeyOk);
  assert(app.screen == ScreenDevices && !app.device_count && !app.results_loaded);
}

static void test_traffic_collects_during_inspection_and_returns_to_latest(void) {
  App app = {.screen = ScreenTraffic, .recording = true};
  app_receive(&app, WireEvent, 0, "traffic\tW\tvictim -> target\t2902\t16\t0100\tWRITE");
  app_receive(&app, WireEvent, 0, "traffic\tN\ttarget -> victim\tfeed\t15\t1234\tNOTIFY");
  assert(app.event_count == 2 && app.selected == 1);
  assert(!strcmp(app_traffic_at(&app, 1)->data, "1234"));
  press(&app, InputKeyOk);
  assert(app.paused && app.screen == ScreenEvent);
  // Reproduce a long capture while details stay open, exceeding the retained window.
  for (unsigned i = 0; i < EVENT_COUNT * 3; i++) {
    char record[100];
    snprintf(record, sizeof(record), "traffic\tN\ttarget -> victim\tfeed\t15\t%04X\tNOTIFY", i);
    tick += 100;
    app_receive(&app, WireEvent, 0, record);
  }
  assert(app.event_count == EVENT_COUNT && app.event_total == EVENT_COUNT * 3 + 2);
  assert(!strcmp(app.inspected_event.data, "1234") && app.event_at == tick);
  char oldest[5], newest[5];
  snprintf(oldest, sizeof(oldest), "%04X", EVENT_COUNT * 2);
  snprintf(newest, sizeof(newest), "%04X", EVENT_COUNT * 3 - 1);
  assert(!strcmp(app_traffic_at(&app, 0)->data, oldest));
  assert(!strcmp(app_traffic_at(&app, EVENT_COUNT - 1)->data, newest));
  assert(app.recording && !app.capture_stopping);
  sent[0] = 0;
  press(&app, InputKeyOk);
  assert(app.screen == ScreenEvent && !sent[0]);
  press(&app, InputKeyBack);
  assert(app.screen == ScreenTraffic && !app.paused && app.selected == EVENT_COUNT - 1);
  app_receive(&app, WireEvent, 0, "traffic\tW\tvictim -> target\t2902\t16\t0100\tWRITE");
  assert(app_traffic_at(&app, app.selected)->operation == 'W');
  app_traffic_reset(&app);
}

static void test_browsing_does_not_stop_receiving(void) {
  App app = {.screen = ScreenTraffic};
  for (unsigned i = 0; i < EVENT_COUNT; i++) {
    char record[100];
    snprintf(record, sizeof(record), "traffic\tW\tvictim -> target\tfeed\t13\t%04X\tWRITE", i);
    app_receive(&app, WireEvent, 0, record);
  }
  press(&app, InputKeyUp);
  char prior[5]; snprintf(prior, sizeof(prior), "%04X", EVENT_COUNT - 2);
  assert(app.paused && !strcmp(app_traffic_at(&app, app.selected)->data, prior));
  app_receive(&app, WireEvent, 0, "traffic\tN\ttarget -> victim\tfeed\t15\t1234\tNOTIFY");
  assert(!strcmp(app_traffic_at(&app, app.selected)->data, prior));
  press(&app, InputKeyRight);
  assert(!app.paused && !strcmp(app_traffic_at(&app, app.selected)->data, "1234"));
  press(&app, InputKeyRight);
  assert(!app.paused);
  press(&app, InputKeyLeft);
  app_receive(&app, WireEvent, 0, "traffic\tW\tvictim -> target\tfeed\t13\tabcd\tWRITE");
  assert(app.paused && app.event_total == EVENT_COUNT + 2);
  app_receive(&app, WireEvent, 0, "traffic\tinvalid");
  assert(app.event_total == EVENT_COUNT + 2);
  press(&app, InputKeyBack);
  assert(app.screen == ScreenSession && app.selected == 1);
  press(&app, InputKeyOk);
  assert(!app.paused && !strcmp(app_traffic_at(&app, app.selected)->data, "abcd"));
  app_traffic_reset(&app);
  app_receive(&app, WireEvent, 0, "traffic\tR\ttarget -> victim\t2a00\t3\t01\tREAD");
  assert(app.event_count == 1 && app.event_total == 1 && app.selected == 0);
  assert(!strcmp(app_traffic_at(&app, 0)->uuid, "2a00"));
  app_traffic_reset(&app);
}

static void test_diagnostics_compatibility(void) {
  App app = {0};
  app_receive(&app, WireEvent, 0,
              "status\t0\t0\t1\t0\t1\t2\thits:0 ram:55128 largest:30720 uart_us:83");
  assert(app.phone_connected && app.board_dropped == 2);
  assert(app.internal_ram == 55128 && app.largest_block == 30720 && app.telemetry_us == 83);
  app_receive(&app, WireEvent, 0, "status\t0\t0\t0\t0\t1\t0\thits:0");
  assert(!app.phone_connected && app.internal_ram == 0 && app.telemetry_us == 0);
}

static void test_capture_back_requests_browser_and_preserves_file(void) {
  App app = {.screen = ScreenCapture, .page = 2};
  snprintf(app.capture_path, sizeof(app.capture_path), CAPTURE_DIR "/capture-0003.pcapng");
  press(&app, InputKeyBack);
  assert(app.screen==ScreenCaptureActions && !app.browse_requested);
  press(&app, InputKeyBack);
  assert(app.browse_requested && app.screen == ScreenHome && app.selected == 3);
  assert(!strcmp(app.capture_path, CAPTURE_DIR "/capture-0003.pcapng"));
  app.browse_requested = false;
  press(&app, InputKeyOk);
  assert(app.browse_requested && app.screen == ScreenHome);
}

static void test_target_setup_preserves_context(void) {
  App app = {.screen = ScreenDevices, .device_count = 3, .selected = 2,
             .online = true, .capture_capable = true};
  snprintf(app.devices[2].mac, sizeof(app.devices[2].mac), "02:00:00:00:00:12");
  press(&app, InputKeyOk);
  assert(app.screen == ScreenTarget && !strcmp(app.selected_device.mac, "02:00:00:00:00:12"));
  press(&app, InputKeyDown);
  press(&app, InputKeyOk);
  assert(app.capture_on_start && !app.recording && app.screen == ScreenTarget);
  press(&app, InputKeyDown);
  press(&app, InputKeyOk);
  assert(app.screen == ScreenHooks);
  press(&app, InputKeyBack);
  assert(app.screen == ScreenTarget && app.selected == 2 && app.capture_on_start);
  press(&app, InputKeyBack);
  assert(app.screen == ScreenDevices && app.selected == 2);
}

static void test_capture_ready_precedes_start(void) {
  App app = {.screen = ScreenDevices, .device_count = 1, .online = true, .state = 2,
             .recording = true, .capture_on_start = true};
  snprintf(app.devices[0].mac, sizeof(app.devices[0].mac), "02:00:00:00:00:12");
  press(&app, InputKeyOk);
  snprintf(app.devices[0].mac, sizeof(app.devices[0].mac), "11:22:33:44:55:66");
  sent[0] = 0;
  press(&app, InputKeyOk);
  assert(app.session_operation == SessionPreparingCapture && !sent[0]);
  app_receive(&app, WireEvent, 0, "target\t11:22:33:44:55:66");
  app_session_refresh(&app);
  assert(!sent[0]);
  app.capture_ready = true;
  app_session_refresh(&app);
  assert(!strcmp(sent, "start\t02:00:00:00:00:12"));
  app_receive(&app, WireReply, app.session_command, "ok\taccepted");
  app_receive(&app, WireEvent, 0, "status\t7\t1\t0\t0\t0\t0\thits:0");
  app_session_refresh(&app);
  assert(app.session_operation == SessionNone && app.screen == ScreenSession);
}

static void test_stop_waits_for_idle_then_saves(void) {
  App app = {.online = true, .state = 4, .recording = true, .capture_ready = true,
             .running = true, .target_connected = true};
  sent[0] = 0;
  app_session_stop(&app, true);
  assert(app.session_operation == SessionStopping && !sent[0] && !app.capture_stopping);
  app.state = 7;
  app_session_refresh(&app);
  assert(!strcmp(sent, "stop"));
  uint16_t command = app.session_command;
  app_receive(&app, WireReply, command + 1, "ok\taccepted");
  assert(!app.session_accepted);
  app_receive(&app, WireReply, command, "ok\taccepted");
  app_session_refresh(&app);
  assert(app.session_operation == SessionStopping && app.running && !app.capture_stopping);
  app_receive(&app, WireEvent, 0, "status\t0\t0\t0\t0\t0\t0\thits:0");
  app_session_refresh(&app);
  assert(app.session_operation == SessionSaving && app.capture_stopping && app.running);
  app.recording = false;
  app.capture_complete = true;
  app_session_refresh(&app);
  assert(app.session_operation == SessionStopped && !app.running);
}

static void test_stop_confirms_even_cached_idle_and_retries_busy(void) {
  App app = {.online = true, .state = 0};
  app_session_stop(&app, false);
  assert(app.session_operation == SessionStopping && app.session_command);
  app_receive(&app, WireReply, app.session_command,
              "error\ttransition in progress; retry stop");
  assert(!app.session_command && app.session_operation == SessionStopping);
  tick += 600;
  app_session_refresh(&app);
  assert(app.session_command && !app.session_accepted);
  tick += 31000;
  app_session_refresh(&app);
  assert(app.session_operation == SessionStopFailed && app.screen == ScreenSessionProgress);
  assert(strstr(app.session_error, "not confirmed"));
  press(&app, InputKeyOk);
  assert(app.session_operation == SessionStopping && app.session_command);
  app.online = false;
  app_session_refresh(&app);
  assert(app.session_operation == SessionStopFailed && strstr(app.session_error, "link lost"));
}

static void test_save_preserves_confirmed_stop_and_external_state(void) {
  App app = {.session_operation = SessionSaving, .recording = false, .online = false,
             .screen = ScreenSessionProgress};
  app_session_refresh(&app);
  assert(app.session_operation == SessionStopped && !app.capture_complete);
  app.online = true;
  app.state = 7;
  app.target_connected = true;
  app_session_refresh(&app);
  assert(app.session_operation == SessionNone && app.screen == ScreenSession);
  assert(app.page == 1 && app.target_connected);
  app.session_operation = SessionSaving;
  app_session_refresh(&app);
  assert(app.session_operation == SessionStopFailed && app.target_connected);
}

static void test_settings_setup_and_back_paths(void) {
  App app = {.screen = ScreenSettings, .online = true};
  assert(app_rows(&app) == 3);
  press(&app, InputKeyOk);
  assert(app.screen == ScreenWifi && !strcmp(sent, "wifi_get"));
  app_receive(&app, WireEvent, 0, "wifi\tboth\t426f617264\t486f6d65\tconnected\t10.0.0.2"
              "\t1\t1\t0\t");
  assert(app.wifi_loaded && app.wifi_mcp);
  press(&app, InputKeyDown);
  press(&app, InputKeyOk);
  assert(app.screen == ScreenWifiStatus);
  press(&app, InputKeyBack);
  assert(app.screen == ScreenWifi && app.selected == 1);
  press(&app, InputKeyDown);
  press(&app, InputKeyOk);
  assert(app.screen == ScreenWifiAp);
  press(&app, InputKeyUp); // Mode row, without saving it.
  press(&app, InputKeyOk);
  assert(app.wifi_dirty);
  press(&app, InputKeyBack);
  assert(app.screen == ScreenWifiDiscard);
  press(&app, InputKeyDown);
  press(&app, InputKeyOk);
  assert(!app.wifi_dirty && app.screen == ScreenWifi && app.selected == 2);
  press(&app, InputKeyBack);
  press(&app, InputKeyDown);
  press(&app, InputKeyOk);
  assert(app.screen == ScreenMcp);
  app.wifi_loaded = true;
  press(&app, InputKeyDown);
  press(&app, InputKeyOk);
  assert(app.screen == ScreenMcpInfo);
  press(&app, InputKeyBack);
  assert(app.screen == ScreenMcp && app.selected == 1);
  press(&app, InputKeyDown);
  press(&app, InputKeyOk);
  strcpy(app.wifi_key, "private-key");
  press(&app, InputKeyBack);
  assert(!app.wifi_key[0] && app.screen == ScreenMcp && app.selected == 2);
  press(&app, InputKeyBack);
  press(&app, InputKeyDown);
  press(&app, InputKeyOk);
  assert(app.screen == ScreenUart);
  press(&app, InputKeyUp);
  press(&app, InputKeyOk);
  assert(app.screen == ScreenDiagnostics);
  press(&app, InputKeyBack);
  assert(app.screen == ScreenUart && app.selected == 3);
  press(&app, InputKeyBack);
  assert(app.screen == ScreenSettings && app.selected == 2);
}

static void test_browser_approval_requires_flipper_button(void) {
  App app = {.screen = ScreenSession, .online = true};
  app_receive(&app, WireEvent, 0, "pair_request\t42\t192.168.1.12");
  assert(app.screen == ScreenPair && app.pair_id == 42);
  assert(!strcmp(app.pair_ip, "192.168.1.12"));
  sent[0] = 0;
  press(&app, InputKeyBack);
  assert(app.screen == ScreenSession && !strcmp(sent, "pair_deny\t42"));
  app_receive(&app, WireEvent, 0, "pair_request\t43\t192.168.1.12");
  sent[0] = 0;
  press(&app, InputKeyOk);
  assert(app.screen == ScreenSession && !strcmp(sent, "pair_allow\t43"));
  app_receive(&app, WireEvent, 0, "pair_request\t44\tbad-ip");
  assert(app.screen == ScreenSession);
  app_receive(&app, WireEvent, 0, "pair_request\t45\t192.168.1.12");
  tick += 60000;
  app_pair_refresh(&app);
  assert(app.screen == ScreenSession && !app.pair_id);
}

static void test_replay_flow(void) {
  App app = {.screen=ScreenRemote, .online=true, .replay_capable=true,
             .replay_loaded=true, .replay_size=2, .results_loaded=true, .device_count=2};
  strcpy(app.devices[1].mac,"02:00:00:00:00:12");
  strcpy(app.devices[1].name,"My device");
  sent[0]=0;
  press(&app,InputKeyBack);
  assert(app.screen==ScreenReplayDevices && !sent[0]);
  press(&app,InputKeyDown); press(&app,InputKeyOk);
  assert(app.screen==ScreenRemote && !strcmp(app.replay_target.mac,app.devices[1].mac) && !sent[0]);
  press(&app,InputKeyBack);
  assert(app.selected==1);
  press(&app,InputKeyOk);
  press(&app,InputKeyOk);
  assert(app.replay_stage==1 && !strncmp(sent,"replay_upload_begin",19));
  assert(app.replay_upload);
  uint16_t command=app.replay_command;
  press(&app,InputKeyOk); /* A second OK must never stop or send again. */
  assert(app.replay_command==command);
  app_receive(&app,WireReply,app.replay_command,"ok\treplay");
  assert(app.replay_stage==2 && strstr(sent,"\te30="));
  app_receive(&app,WireReply,app.replay_command,"ok\treplay");
  assert(app.replay_stage==3 && !strncmp(sent,"replay_upload_commit",20));
  assert(!app.replay_upload);
  app_receive(&app,WireReply,app.replay_command,"ok\treplay");
  assert(app.replay_stage==4 && !strncmp(sent,"replay_run\t",11));
  app_receive(&app,WireReply,app.replay_command,"ok\treplay");
  char event[200];
  snprintf(event,sizeof(event),"replay_status\t42\twaiting\tflipper\t%s\t%s\t1\t3\t4\t",app.replay_id,app.replay_target.mac);
  app_receive(&app,WireEvent,0,event);
  assert(app.replay_busy && app.replay_step==3);
  press(&app,InputKeyOk); assert(app.replay_busy && !app.replay_cancel_pending);
  press(&app,InputKeyBack); assert(app.replay_cancel_pending);
  tick+=501; app_replay_refresh(&app); assert(!strncmp(sent,"replay_cancel\t",14));
  snprintf(event,sizeof(event),"replay_status\t42\tcancelled\tflipper\t%s\t%s\t0\t3\t4\tCancelled",app.replay_id,app.replay_target.mac);
  app_receive(&app,WireEvent,0,event);
  assert(!app.replay_busy && !app.replay_cancel_pending && app.screen==ScreenRemote);
  app_receive(&app,WireEvent,0,"replay_status\t43\tidle\t\t\t\t0\t0\t0\t");
  assert(!app.replay_target.mac[0] && strstr(app.replay_error,"restarted"));
  strcpy(app.replay_target.mac,"02:00:00:00:00:12");
  press(&app,InputKeyOk);
  assert(app.replay_upload && app.replay_stage==1);
  press(&app,InputKeyBack);
  assert(!app.replay_upload && !app.replay_busy && strstr(app.replay_error,"Cancelled"));
  assert(strstr(sent,"replay_upload_abort"));
  char name[64];
  const char *json="{\"name\":\"Warm \\u00e9\",\"steps\":[{\"name\":\"nested\"}]}";
  assert(replay_file_name(json,strlen(json),name) && !strcmp(name,"Warm \xc3\xa9"));
  json="{\"name\":\"One\",\"name\":\"Two\"}";
  assert(!replay_file_name(json,strlen(json),name));
}

typedef struct { const char *bytes; size_t at, limit; } MetadataSource;
static int metadata_byte(void *context) {
  MetadataSource *s=context;
  return s->at<s->limit?(unsigned char)s->bytes[s->at++]:-1;
}
static void test_streamed_metadata(void) {
  char file[REPLAY_FILE_MAX], name[64];
  memset(file,' ',sizeof(file));
  const char *json="{\"setup\":[],\"name\":\"Maximum action\",\"steps\":[]}";
  memcpy(file,json,strlen(json));
  MetadataSource source={.bytes=file,.limit=sizeof(file)};
  assert(replay_file_name_stream(metadata_byte,&source,sizeof(file),name));
  assert(!strcmp(name,"Maximum action") && source.at==sizeof(file));
  source.at=0; source.limit=strlen(json); /* A short SD read must not masquerade as EOF. */
  assert(!replay_file_name_stream(metadata_byte,&source,sizeof(file),name));
  source.at=0; source.limit=sizeof(file); file[sizeof(file)-1]=0;
  assert(!replay_file_name_stream(metadata_byte,&source,sizeof(file),name));
}

static void test_capture_remote_flow(void) {
  static const char capture[32]="offline parser fixture";
  file_data=capture; file_size=sizeof(capture);
  App app={.screen=ScreenRemote,.online=true,.replay_capable=true,.replay_capture_capable=true,
           .replay_capture=true,.replay_loaded=true};
  strcpy(app.replay_name,"Saved capture"); strcpy(app.replay_path,"/ext/capture.pcapng");
  strcpy(app.replay_target.mac,"02:00:00:00:00:12");
  app_replay_import(&app);
  assert(app.replay_preparing && strstr(sent,"replay_capture_begin"));
  app_receive(&app,WireReply,app.replay_command,"ok\treplay");
  assert(strstr(sent,"replay_upload_chunk"));
  app_receive(&app,WireReply,app.replay_command,"ok\treplay");
  assert(strstr(sent,"replay_capture_commit") && !app.replay_upload);
  char event[180];
  snprintf(event,sizeof(event),"replay_capture_count\t%s\t2",app.replay_token);
  app_receive(&app,WireEvent,0,event);
  for (unsigned i=0;i<2;i++) {
    snprintf(event,sizeof(event),"replay_capture_connection\t%s\t%u\t01:02:03:04:05:06\t%u",app.replay_token,i,i+1);
    app_receive(&app,WireEvent,0,event);
  }
  app_receive(&app,WireReply,app.replay_command,"ok\treplay");
  assert(app.screen==ScreenReplayConnections && !app.replay_busy && !app.replay_prepared);
  /* Background scan refreshes must not replace the recorded connection list. */
  app_receive(&app,WireEvent,0,"status\t2\t0\t0\t0\t0\t0\tram:1000");
  app_receive(&app,WireEvent,0,"device\t0\t02:00:00:00:00:10\t-30\tLive scan device");
  app_receive(&app,WireReply,app.results_id,"ok\tresults");
  assert(!strcmp(app.replay_connections[0].mac,"01:02:03:04:05:06") && app.replay_connections[0].frame==1);
  press(&app,InputKeyDown); press(&app,InputKeyOk);
  assert(app.replay_connection==1 && strstr(sent,"replay_capture_select"));
  uint16_t id=app.replay_command;
  press(&app,InputKeyOk); assert(app.replay_command==id); /* Ignore repeated OK during conversion. */
  app_receive(&app,WireReply,app.replay_command,"ok\treplay");
  assert(app.screen==ScreenRemote && app.replay_prepared && !app.replay_busy && !strstr(sent,"replay_run"));
  assert(!app.replay_connections);
  press(&app,InputKeyOk); assert(strstr(sent,"replay_run") && app.replay_stage==4);
  app.replay_busy=false; app.replay_preparing=false;
  app_replay_import(&app); press(&app,InputKeyBack);
  assert(!app.replay_upload && !app.replay_busy && strstr(sent,"replay_upload_abort"));
  app_replay_import(&app);
  char abort[80]; snprintf(abort,sizeof(abort),"replay_upload_abort\t%s",app.replay_token);
  app_receive(&app,WireReply,app.replay_command,"error\tCapture upload failed");
  assert(!strcmp(sent,abort) && !app.replay_upload && !app.replay_busy && !app.replay_prepared);
  app_replay_import(&app);
  snprintf(abort,sizeof(abort),"replay_upload_abort\t%s",app.replay_token);
  tick+=4001; app_replay_refresh(&app);
  assert(!strcmp(sent,abort) && !app.replay_upload && !app.replay_busy);
  app.screen=ScreenCapture; app.capture_pcap=true; strcpy(app.capture_path,"/ext/another.pcapng");
  press(&app,InputKeyOk);
  assert(app.replay_browse && app.replay_open_path && !strcmp(app.replay_path,"/ext/capture.pcapng"));
  file_data="{}"; file_size=2;
}

static void test_expired_capture_reload_and_scan_reset(void) {
  static const char capture[32]="offline parser fixture";
  file_data=capture;file_size=sizeof(capture);
  App app={.screen=ScreenRemote,.online=true,.replay_capable=true,.replay_capture_capable=true,
    .replay_capture=true,.replay_loaded=true,.replay_prepared=true};
  strcpy(app.replay_name,"Saved capture");strcpy(app.replay_path,"/ext/example.pcapng");
  strcpy(app.replay_target.mac,"02:00:00:00:00:01");strcpy(app.replay_token,"expired");
  press(&app,InputKeyOk);
  app_receive(&app,WireReply,app.replay_command,"error\tReplay file expired; reload capture");
  assert(!app.replay_prepared && !app.replay_busy);
  press(&app,InputKeyOk);assert(strstr(sent,"replay_capture_begin"));
  app.replay_stage=6; app.replay_preparing=true;
  app.replay_command=77; app.screen=ScreenReplayConnections;
  app_receive(&app,WireReply,77,"error\tInvalid replay command");
  assert(!app.replay_prepared && !app.replay_busy && app.screen==ScreenRemote);
  assert(strstr(app.replay_error,"Capture expired"));
  press(&app,InputKeyBack);
  app.replay_boot=42;app.results_loaded=true;app.device_count=3;
  app_receive(&app,WireEvent,0,"replay_status\t43\tidle\t\t\t\t0\t0\t0\t");
  assert(!app.results_loaded && !app.device_count && !app.replay_target.mac[0]);
  app.screen=ScreenReplayDetails;app.replay_connected=true;
  press(&app,InputKeyOk);assert(!strcmp(sent,"replay_disconnect") && app.screen==ScreenRemote);
  file_data="{}";file_size=2;
}

static void test_new_capture_always_scans(void) {
  static const char capture[32]="offline parser fixture";
  file_data=capture; file_size=sizeof(capture);
  App app={.screen=ScreenRemote,.online=true,.replay_capable=true,.replay_capture_capable=true};
  const char *names[]={"Tile On","capture-0066","Tile On"};
  const char *macs[]={"EF:FA:F8:19:DA:67","FF:25:02:08:06:7E","EF:FA:F8:19:DA:67"};
  strcpy(app.replay_target.mac,"FF:25:02:08:06:7E");
  for (unsigned i=0;i<3;i++) {
    char path[128],event[180];
    snprintf(path,sizeof(path),"/ext/apps_data/gattacker/%s.pcapng",names[i]);
    app.replay_prepared=true; app.replay_step=app.replay_total=15;
    strcpy(app.replay_error,"Service missing or UUID is ambiguous");
    app_replay_select_file(&app,path,names[i],sizeof(capture),true);
    assert(!app.replay_target.mac[0] && !app.replay_prepared && !app.replay_error[0]);
    assert(!app.replay_step && !app.replay_total && !strcmp(app.replay_name,names[i]));
    app_replay_import(&app);
    app_receive(&app,WireReply,app.replay_command,"ok\treplay");
    app_receive(&app,WireReply,app.replay_command,"ok\treplay");
    snprintf(event,sizeof(event),"replay_capture_count\t%s\t1",app.replay_token);
    app_receive(&app,WireEvent,0,event);
    snprintf(event,sizeof(event),"replay_capture_connection\t%s\t0\t%s\t1",app.replay_token,macs[i]);
    app_receive(&app,WireEvent,0,event);
    app_receive(&app,WireReply,app.replay_command,"ok\treplay");
    app_receive(&app,WireReply,app.replay_command,"ok\treplay");
    assert(app.screen==ScreenReplayDevices && app.replay_prepared && app.scan_id && !strcmp(sent,"scan"));
    press(&app,InputKeyOk); assert(!app.replay_target.mac[0] && !strcmp(sent,"scan"));
    app_receive(&app,WireReply,app.scan_id,"ok\tscan");
    app_receive(&app,WireEvent,0,"status\t1\t0\t0\t0\t0\t0\tram:1000");
    app_receive(&app,WireEvent,0,"status\t2\t0\t0\t0\t0\t0\tram:1000");
    snprintf(event,sizeof(event),"device\t0\t%s\t-40\tTest target",macs[i]);
    app_receive(&app,WireEvent,0,event);
    app_receive(&app,WireReply,app.results_id,"ok\tresults");
    press(&app,InputKeyOk);
    assert(app.screen==ScreenRemote && !app.replay_busy && !strcmp(app.replay_target.mac,macs[i]));
    press(&app,InputKeyOk);
    assert(app.replay_stage==4 && strstr(sent,"replay_run\t") && strstr(sent,macs[i]));
    snprintf(event,sizeof(event),"replay_status\t42\tcompleted\tflipper\t%s\t%s\t1\t15\t15\t",app.replay_id,macs[i]);
    app_receive(&app,WireEvent,0,event);
    assert(!app.replay_busy);
  }
  file_data="{}"; file_size=2;
}

static void test_previous_replay_failure(void) {
  App app={.screen=ScreenHome};
  app_receive(&app,WireEvent,0,"replay_status\t42\tfailed\tflipper\tprevious-run\t01:02:03:04:05:06\t0\t10\t16\tExpected device reply was not received");
  assert(app.replay_step==10 && app.replay_total==16 && strstr(app.replay_error,"reply"));
  app_home_select(&app, HomeRemote);
  press(&app,InputKeyOk);
  assert(app.screen==ScreenRemote && !app.replay_list_requested && !app.replay_busy);
  press(&app,InputKeyDown);
  assert(app.screen==ScreenReplayDetails);
}

static void test_error_paging(void) {
  App app={.screen=ScreenReplayDetails,.page=2};
  const char *message="The selected capture could not be loaded. Record from before connecting, include service discovery and notifications, then save the complete recording before trying again. This last sentence must remain readable.";
  app_notice(&app,message);
  assert(!strcmp(app.message,message) && app.notice_page==0 && app.page==2);
  app.notice_pages=3; /* Page count supplied by the renderer. */
  press(&app,InputKeyDown); assert(app.notice && app.notice_page==1 && app.page==2);
  press(&app,InputKeyOk); assert(app.notice && app.notice_page==2);
  press(&app,InputKeyDown); assert(app.notice_page==2);
  press(&app,InputKeyUp); assert(app.notice_page==1);
  press(&app,InputKeyBack); assert(!app.notice && app.page==2);
  app_notice(&app,message); assert(app.notice_page==0);
  app.notice_pages=2;
  press(&app,InputKeyOk); assert(app.notice);
  press(&app,InputKeyOk); assert(!app.notice);
  Screen screens[]={ScreenWifiStatus,ScreenMcpInfo,ScreenSessionProgress};
  for (unsigned i=0;i<sizeof(screens)/sizeof(screens[0]);i++) {
    app_open(&app,screens[i]); app.page_count=3;
    press(&app,InputKeyDown); press(&app,InputKeyDown); press(&app,InputKeyDown);
    assert(app.page==2);
    press(&app,InputKeyUp); assert(app.page==1);
  }
}

static void test_scan_controls(void) {
  App app = {.online = true, .wifi_loaded = true};
  app_open(&app, ScreenHome);
  press(&app, InputKeyOk);
  assert(app.screen == ScreenDevices && app.scan_id);
  app_draw(NULL, &app);
  assert(!strstr(drawn[63], "Scan"));
  app_open(&app, ScreenReplayDevices);
  app_draw(NULL, &app);
  assert(strstr(drawn[63], "Files") && !strstr(drawn[63], "Scan"));
  app.scan_id = 0;
  app_draw(NULL, &app);
  assert(strstr(drawn[63], "Scan"));
  app.online = false;
  app.device_count = 1;
  press(&app, InputKeyOk);
  assert(app.screen == ScreenReplayDevices && !app.replay_target.mac[0]);
}

static void test_pair_keeps_preview(void) {
  App app = {.screen = ScreenCapture, .online = true, .capture_pcap = true,
             .page = 2, .page_count = 3};
  app.capture_text = malloc(64);
  strcpy(app.capture_text, "1\n2\n3\n4\n5\n6\n7\n8\nSaved capture");
  app_receive(&app, WireEvent, 0, "pair_request\t55\t192.168.1.12");
  assert(app.screen == ScreenPair);
  press(&app, InputKeyBack);
  assert(app.screen == ScreenCapture && app.capture_text && app.page == 2 && app.page_count == 3);
  app_draw(NULL, &app);
  assert(strstr(drawn[22], "Saved capture"));
  app_receive(&app, WireEvent, 0, "pair_request\t56\t192.168.1.12");
  tick += 60000;
  app_pair_refresh(&app);
  assert(app.screen == ScreenCapture && app.capture_text && app.page == 2 && app.page_count == 3);
  press(&app, InputKeyBack);
  assert(app.screen == ScreenCaptureActions && app.selected == 2);
  app_receive(&app, WireEvent, 0, "pair_request\t57\t192.168.1.12");
  press(&app, InputKeyBack);
  assert(app.screen == ScreenCaptureActions && app.selected == 2);
  app_open(&app, ScreenHome);
  assert(!app.capture_text);
}

static void test_export_exit_and_stop(void) {
  App app = {.screen = ScreenExit, .running = true, .online = true, .capture_exporting = true};
  capture_toggles = 0;
  press(&app, InputKeyOk);
  assert(app.running && app.exit_after_capture && app.screen == ScreenRecording);
  assert(!capture_toggles && app.recording_return == ScreenHome);
  app_draw(NULL, &app);
  assert(strstr(drawn[63], "Home"));
  press(&app, InputKeyBack);
  assert(app.screen == ScreenHome && !app.selected && !app.exit_after_capture);
  app_open(&app, ScreenUart);
  for (unsigned i = 0; i < 3; i++) {
    app.selected = i;
    press(&app, InputKeyOk);
    assert(app.notice && !app.port && !app.baud_index);
    press(&app, InputKeyBack);
  }
  app_session_stop(&app, true);
  assert(app.session_had_capture && app.session_command);
  app_receive(&app, WireReply, app.session_command, "ok\taccepted");
  app_session_refresh(&app);
  assert(app.session_operation == SessionSaving && !capture_toggles);
  app_session_refresh(&app);
  assert(app.session_operation == SessionSaving && app.running && app.capture_exporting);
  app.capture_exporting = false;
  app.capture_complete = true;
  strcpy(app.capture_path, "/ext/saved.pcapng");
  app_session_refresh(&app);
  assert(app.session_operation == SessionStopped && !app.running);
  app.capture_complete = false;
  app.capture_path[0] = 0;
  app_draw(NULL, &app);
  assert(strstr(drawn[49], "Capture not saved"));
}

static void test_replay_file_handoff(void) {
  App app = {.screen = ScreenCaptureActions, .online = true, .capture_pcap = true,
             .replay_capable = true, .replay_capture_capable = true, .recording = true};
  app_replay_select_file(&app, "/ext/old.json", "Old", 20, false);
  strcpy(app.replay_target.mac, "01:02:03:04:05:06");
  strcpy(app.capture_path, "/ext/new.pcapng");
  press(&app, InputKeyOk);
  assert(app.replay_browse && app.replay_open_path && !strcmp(app.replay_path, "/ext/old.json"));
  app_replay_browse(&app);
  assert(app.notice && !app.replay_browse && !app.replay_open_path && !app.replay_load);
  assert(app.screen == ScreenCaptureActions && !strcmp(app.replay_path, "/ext/old.json"));
  press(&app, InputKeyBack);
  app.recording = false;
  app_open(&app, ScreenCapture);
  press(&app, InputKeyOk);
  app_replay_browse(&app); /* Current fixture is too short for a capture. */
  assert(app.screen == ScreenCapture && app.notice && !app.replay_open_path);
  assert(!strcmp(app.replay_path, "/ext/old.json") && !strcmp(app.replay_name, "Old"));
  assert(!strcmp(app.replay_target.mac, "01:02:03:04:05:06"));
  press(&app, InputKeyBack);
  app_open(&app, ScreenReplayLibrary);
  app.replay_action_count = 1;
  app.selected = 1;
  press(&app, InputKeyOk);
  app_replay_browse(&app); /* Cancel the native picker. */
  assert(app.screen == ScreenReplayLibrary && app.selected == 1 && !app.notice);
  assert(!strcmp(app.replay_path, "/ext/old.json") && !app.replay_capture);
  browser_choice = "/ext/bad.json";
  press(&app, InputKeyOk);
  app_replay_browse(&app);
  assert(app.notice && app.screen == ScreenReplayLibrary && app.selected == 1);
  assert(!strcmp(app.replay_path, "/ext/old.json") && !app.replay_capture);
  browser_choice = NULL;
  press(&app, InputKeyBack);
  app_open(&app, ScreenCaptureActions);
  file_size = 32;
  press(&app, InputKeyOk);
  app_replay_browse(&app);
  assert(app.screen == ScreenRemote && app.replay_capture && app.replay_preparing);
  assert(!strcmp(app.replay_path, "/ext/new.pcapng") && !strcmp(app.replay_name, "new"));
  assert(!app.replay_target.mac[0] && !app.replay_open_path);
  press(&app, InputKeyBack);
  file_size = 2;
}

static void test_replay_timeout_controls(void) {
  App app = {.screen = ScreenRemote, .replay_connected = true, .replay_loaded = true,
             .replay_busy = true, .replay_stage = 4, .replay_command = 51, .replay_at = tick};
  strcpy(app.replay_target.mac, "01:02:03:04:05:06");
  tick += 4001;
  app_replay_refresh(&app);
  assert(app.replay_uncertain && !app.replay_busy);
  app_draw(NULL, &app);
  assert(strstr(drawn[42], "press Down") && !strstr(drawn[63], "Replay"));
  assert(!strstr(drawn[52], "Files") && strstr(drawn[52], "Details"));
  sent[0] = 0;
  press(&app, InputKeyOk);
  press(&app, InputKeyDown);
  assert(app.screen == ScreenReplayDetails && !sent[0]);
  app_draw(NULL, &app);
  assert(strstr(drawn[22], "No reply"));
  app.online = true;
  app.replay_capable = true;
  app.page = 99;
  app_draw(NULL, &app);
  assert(app.page + 1 == app.page_count && !strstr(drawn[63], "Disconnect"));
  press(&app, InputKeyOk);
  assert(app.screen == ScreenRemote && !sent[0]);
  app.replay_uncertain = false;
  press(&app, InputKeyRight);
  app_draw(NULL, &app);
  app.page = app.page_count - 1;
  app_draw(NULL, &app);
  assert(strstr(drawn[63], "Disconnect"));
  press(&app, InputKeyOk);
  assert(!strcmp(sent, "replay_disconnect"));
}

static void test_wifi_live_status(void) {
  App app = {.screen = ScreenWifiStatus};
  app_receive(&app, WireEvent, 0,
              "wifi\tboth\t426f617264\t486f6d65\tconnection_failed\t\t1\t1\t215\tNo access point");
  app_draw(NULL, &app);
  assert(strstr(drawn[52], "No access point") && app.page_count == 2);
  press(&app, InputKeyDown);
  app_draw(NULL, &app);
  assert(strstr(drawn[22], "Reason 215"));
  /* A full-size error must keep its last bytes when the reason cannot fit. */
  char record[256], error[128];
  memset(error, 'x', sizeof(error));
  strcpy(error + sizeof(error) - sizeof("END"), "END");
  snprintf(record, sizeof(record),
           "wifi\tboth\t426f617264\t486f6d65\tconnection_failed\t\t1\t1\t215\t%s", error);
  app_receive(&app, WireEvent, 0, record);
  app_draw(NULL, &app);
  assert(!strcmp(app.wifi_error, error));
  app.page = app.page_count - 1;
  app_draw(NULL, &app);
  assert(strstr(drawn[22], "END") || strstr(drawn[32], "END") ||
         strstr(drawn[42], "END") || strstr(drawn[52], "END"));
  app_receive(&app, WireEvent, 0,
              "wifi\tboth\t426f617264\t486f6d65\tconnected\t10.0.0.2\t1\t1\t0\t");
  app_draw(NULL, &app);
  assert(app.page == 0 && app.page_count == 1 && strstr(drawn[22], "Connected"));
}

static void test_capture_path_limit(void) {
  App app = {.screen = ScreenHome, .browse_requested = true};
  strcpy(app.capture_path, "/ext/previous.pcapng");
  char path[sizeof(app.capture_path) + 1];
  memset(path, 'a', sizeof(path));
  memcpy(path, CAPTURE_DIR "/", strlen(CAPTURE_DIR "/"));
  strcpy(path + sizeof(path) - sizeof(".pcapng"), ".pcapng");
  browser_choice = path;
  unsigned before = file_open_count;
  app_capture_browse(&app);
  assert(app.notice && strstr(app.message, "path too long") && file_open_count == before);
  assert(app.screen == ScreenHome && !strcmp(app.capture_path, "/ext/previous.pcapng"));
  press(&app, InputKeyBack);
  strcpy(path + sizeof(path) - sizeof(".pcapng") - 1, ".pcapng");
  app_capture_browse(&app);
  assert(!app.notice && app.screen == ScreenCaptureActions && file_open_count == before + 1);
  assert(!strcmp(app.capture_path, path) && app.capture_pcap);
  app_open(&app, ScreenHome);
  browser_choice = NULL;
}

static void test_hello_requires_own_reply(void) {
  App app = {.hello_id=41};
  app_receive(&app, WireEvent, 0, "status\t0\t0\t0\t\t0\t0\t0");
  assert(app.online && !app.hello_ready && app.hello_id==41);
  app_receive(&app, WireReply, 40, "ok\tGATTacker UART v1");
  assert(!app.hello_ready && app.hello_id==41);
  app_receive(&app, WireReply, 41, "ok\tGATTacker UART v1");
  assert(app.hello_ready && !app.hello_id);
  app.hello_ready=false; app.hello_id=42;
  app_receive(&app, WireReply, 42, "error\trules unavailable; retry");
  assert(!app.hello_ready && !app.hello_id);
}

int main(void) {
  test_hello_requires_own_reply();
  test_capture_path_limit();
  test_wifi_live_status();
  test_replay_file_handoff();
  test_replay_timeout_controls();
  test_scan_controls();
  test_pair_keeps_preview();
  test_export_exit_and_stop();
  test_error_paging();
  test_new_capture_always_scans();
  test_expired_capture_reload_and_scan_reset();
  test_previous_replay_failure();
  char renamed[128];
  assert(capture_rename_path("/ext/apps_data/gattacker/capture-0066.pcapng","Sauna preheat",renamed));
  assert(!strcmp(renamed,"/ext/apps_data/gattacker/Sauna preheat.pcapng"));
  assert(!capture_rename_path("/ext/capture.pcapng","../lost",renamed));
  assert(!capture_rename_path("/ext/capture.pcapng","name.",renamed));
  assert(!capture_rename_path("/ext/capture.pcapng","bad:name",renamed));
  assert(!capture_rename_path("/ext/capture.pcapng","",renamed));
  App capture_menu={.screen=ScreenCaptureActions,.capture_pcap=true};
  press(&capture_menu,InputKeyDown); press(&capture_menu,InputKeyOk);
  assert(capture_menu.capture_rename_requested && !capture_menu.replay_browse);
  test_capture_remote_flow();
  test_streamed_metadata();
  test_replay_flow();
  test_browser_approval_requires_flipper_button();
  test_settings_setup_and_back_paths();
  test_detail_navigation();
  test_home_preserves_action_when_session_appears();
  test_notice_does_not_activate_underlying_button();
  test_successful_reply_preserves_notice();
  test_hooks_are_read_only_from_every_entry();
  test_scan_results_sort_after_indexed_stream();
  test_traffic_collects_during_inspection_and_returns_to_latest();
  test_browsing_does_not_stop_receiving();
  test_diagnostics_compatibility();
  test_capture_back_requests_browser_and_preserves_file();
  test_target_setup_preserves_context();
  test_capture_ready_precedes_start();
  test_stop_waits_for_idle_then_saves();
  test_stop_confirms_even_cached_idle_and_retries_busy();
  test_save_preserves_confirmed_stop_and_external_state();
  puts("UI behavior checks passed");
  return 0;
}

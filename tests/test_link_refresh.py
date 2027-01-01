"""Exercise startup recovery and user-command timeouts with production UART logic."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from test_ui_model import ROOT, stage_sources


@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class LinkRefreshTest(unittest.TestCase):
    def test_lost_hello_with_live_status(self):
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            stage_sources(folder)
            source = (ROOT/'app/link/serial.c').read_text()
            # Exercise the actual sender and polling logic; hardware setup and
            # interrupt handlers stay outside this host-side transport test.
            source = source[source.index('uint16_t app_command('):source.index('void app_receive_pending(')]
            (folder/'serial_poll.c').write_text('#include "app.h"\n#include <stdlib.h>\n#include <stdio.h>\n#include <string.h>\n'+source)
            with (folder/'app.h').open('a') as header:
                header.write('\nvoid furi_hal_serial_tx(FuriHalSerialHandle *, const uint8_t *, size_t);\n')
            (folder/'link_test.c').write_text(r'''
#include "app.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint32_t now = 2000;
static char sent[128];
static uint16_t sent_id;
static WireParser parser;
uint32_t furi_get_tick(void) { return now; }
uint32_t furi_ms_to_ticks(uint32_t ms) { return ms; }
static void receive(void *ctx, WireKind kind, uint16_t id, const char *text) {
  (void)ctx; assert(kind == WireCommand);
  sent_id = id; snprintf(sent,sizeof(sent),"%s",text);
}
void furi_hal_serial_tx(FuriHalSerialHandle *serial, const uint8_t *bytes, size_t count) {
  (void)serial;
  for (size_t i=0;i<count;i++) wire_feed(&parser,bytes[i],receive,NULL);
}
void app_notice(App *app,const char *message) {
  app->notice=true; snprintf(app->message,sizeof(app->message),"%s",message);
}
void app_capture_report(App *app) { (void)app; }
bool app_wifi_screen(Screen screen) { (void)screen; return false; }
void app_wifi_reply(App *app,uint16_t id,const char *text) { (void)app;(void)id;(void)text; }
int main(void) {
  App app = {.serial=(void *)1,.online=true,.last_rx=2000};
  app_refresh(&app);
  assert(!strcmp(sent,"hello") && app.hello_id==sent_id && !app.pending_id);
  uint16_t first=app.hello_id;
  now=3101;app.last_rx=now;app_refresh(&app);
  assert(!strcmp(sent,"status") && app.hello_id==first && !app.notice);
  now=5302;app.last_rx=now;app_refresh(&app);
  assert(!strcmp(sent,"hello") && app.hello_id!=first && !app.pending_id && !app.notice);
  // Once the hello reply has been accepted, normal status polling resumes.
  app.hello_ready=true;app.hello_id=0;
  now=6403;app.last_rx=now;app_refresh(&app);
  assert(!strcmp(sent,"status"));
  // A later link loss invalidates capability discovery and starts recovery.
  now=11000;app_refresh(&app);
  assert(!app.online && !app.hello_ready && !strcmp(sent,"hello"));
  // A retry must never replace or suppress an outstanding user command.
  app.online=true;app.last_rx=now;
  uint16_t user=app_command(&app,"scan");
  assert(app.pending_id==user);
  app_command(&app,"hello");
  assert(app.pending_id==user);
  now=15001;app.last_rx=now;app_refresh(&app);
  assert(!app.pending_id && app.notice && strstr(app.message,"No reply"));
  puts("Lost startup handshake recovers despite live status; user errors remain visible");
}
''')
            binary = folder/'link-test'
            subprocess.run(['cc','-std=c17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
                            '-I.','link_test.c','serial_poll.c','core/wire.c','-o',str(binary)],cwd=folder,check=True)
            subprocess.run([str(binary)],check=True)

"""Exercise production SD export completion and failure without device hardware."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from test_ui_model import stage_sources, ROOT

@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class ExportTest(unittest.TestCase):
    def test_complete_and_failed_export(self):
        with tempfile.TemporaryDirectory() as temporary:
            folder=Path(temporary)
            stage_sources(folder)
            with (folder/'app.h').open('a') as header:
                header.write('''
enum {FSAM_WRITE=2,FSOM_CREATE_NEW=3,FSE_OK=0};
int storage_sd_status(Storage *);
void storage_simply_mkdir(Storage *,const char *);
bool storage_file_exists(Storage *,const char *);
bool storage_simply_remove(Storage *,const char *);
uint16_t storage_file_write(File *,const void *,uint16_t);
bool storage_file_seek(File *,uint32_t,bool);
bool storage_file_truncate(File *);
uint32_t furi_hal_rtc_get_timestamp(void);
''')
            (folder/'capture').mkdir(exist_ok=True)
            shutil.copy2(ROOT/'app/capture/capture_export.c',folder/'capture/capture_export.c')
            shutil.copy2(ROOT/'app/capture/capture_record.c',folder/'capture/capture_record.c')
            (folder/'export_test.c').write_text(r'''
#include "app.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static char command[256];
static unsigned removed,bytes,opens;
static bool fail_write,fail_open,fail_close,missing_sd;
static uint32_t tick=1000;
uint32_t furi_get_tick(void) {return tick;}
uint32_t furi_ms_to_ticks(uint32_t n) {return n;}
uint32_t furi_hal_rtc_get_timestamp(void) {return 1000;}
int storage_sd_status(Storage *s) {(void)s;return missing_sd?1:FSE_OK;}
void storage_simply_mkdir(Storage *s,const char *p) {(void)s;(void)p;}
bool storage_file_exists(Storage *s,const char *p) {(void)s;return strstr(p,"capture-0000.")!=NULL;}
bool storage_simply_remove(Storage *s,const char *p) {
  assert(*p && !storage_file_exists(s,p));removed++;return true;
}
bool storage_file_open(File *f,const char *p,int m,int flags) {
  (void)f;assert(!storage_file_exists(NULL,p) && m==FSAM_WRITE && flags==FSOM_CREATE_NEW);
  opens++;bytes=0;return !fail_open;
}
bool storage_file_close(File *f) {(void)f;return !fail_close;}
bool storage_file_seek(File *f,uint32_t p,bool absolute) {(void)f;(void)p;(void)absolute;return true;}
bool storage_file_truncate(File *f) {(void)f;return true;}
uint16_t storage_file_write(File *f,const void *p,uint16_t n) {(void)f;(void)p;if(fail_write)return 0;bytes+=n;return n;}
uint16_t app_command(App *a,const char *s) {(void)a;snprintf(command,sizeof(command),"%s",s);return 1;}
void app_capture_report(App *a) {(void)a;}
void app_serial_capture_buffer(App *a) {(void)a;}
void app_traffic_reset(App *a) {(void)a;}
static void event(App *a,const char *text) {
  char line[256];strcpy(line,text);char *fields[6];size_t n=wire_fields(line,fields,6);
  app_export_receive(a,WireEvent,fields,n);
}
static void finish(App *a,unsigned id,unsigned size) {
  char text[128];snprintf(text,sizeof(text),"capture_export_end\t%u\t%u\t%lu",id,size,(unsigned long)a->capture_export_hash);
  event(a,text);
}

static void request_exit(App *a,bool stop_session) {
  *a=(App){.running=true,.online=true,.recording=true,.capture_ready=true,
           .capture_buffered=true,.capture_token=7,.capture_at=tick};
  if (stop_session) {
    app_session_stop(a,true);
    char *reply[]={"ok","accepted"};
    app_session_receive(a,WireReply,a->session_command,reply,2);
    app_session_refresh(a);
    assert(a->exit_after_stop && a->session_operation==SessionSaving);
  } else {
    app_request_exit(a);
    assert(a->exit_after_capture);
  }
  assert(a->running && a->recording && a->capture_stopping);
}

static void expect_failure(App *a,const char *message) {
  app_capture_refresh(a);
  app_session_refresh(a);
  assert(a->running && a->notice && strstr(a->message,message));
  assert(!a->exit_after_capture && !a->exit_after_stop);
  assert(!a->recording && !a->capture_exporting && !a->capture_complete);
  if (a->session_had_capture) assert(a->session_operation==SessionStopped);
  a->notice=false;
  app_capture_refresh(a);
  app_session_refresh(a);
  assert(a->running && !a->notice);
}

static void failure_cases(bool stop_session) {
  App a;
  unsigned old_removed=removed,old_opens=opens;
  request_exit(&a,stop_session);
  missing_sd=true;
  event(&a,"capture_export_begin\t7\t3\t1\t0");
  missing_sd=false;
  expect_failure(&a,"SD card unavailable");
  assert(opens==old_opens && !a.capture_path[0]);

  request_exit(&a,stop_session);
  fail_open=true;
  event(&a,"capture_export_begin\t7\t3\t1\t0");
  fail_open=false;
  expect_failure(&a,"Cannot create");
  assert(opens==old_opens+1 && removed==old_removed && !a.capture_path[0]);

  request_exit(&a,stop_session);
  event(&a,"capture_export_begin\t7\t0\t1\t0");
  expect_failure(&a,"Invalid capture size");
  assert(opens==old_opens+1 && removed==old_removed);

  request_exit(&a,stop_session);
  char *error[]={"error","RAM stop failed"};
  app_capture_receive(&a,WireReply,a.capture_command,error,2);
  expect_failure(&a,"RAM stop failed");

  request_exit(&a,stop_session);
  char *status[]={"capture_ram","7","ready","1","0","3","200","1","failed","0","1"};
  app_capture_receive(&a,WireEvent,0,status,11);
  expect_failure(&a,"SD copy failed");
  request_exit(&a,stop_session);
  status[2]="empty";
  app_capture_receive(&a,WireEvent,0,status,11);
  expect_failure(&a,"RAM capture ended");

  request_exit(&a,stop_session);
  tick+=30001;
  expect_failure(&a,"RAM recording status lost");

  request_exit(&a,stop_session);
  a.capture_buffered=false;
  fail_close=true;
  app_capture_finish(&a,true);
  fail_close=false;
  expect_failure(&a,"Could not close");

  request_exit(&a,stop_session);
  a.capture_buffered=false;
  fail_write=true;
  app_capture_finish(&a,true);
  fail_write=false;
  expect_failure(&a,"SD write failed");

  request_exit(&a,stop_session);
  a.recording=a.capture_buffered=false; /* Missing terminal event must not imply success. */
  expect_failure(&a,"not confirmed");

  request_exit(&a,stop_session);
  event(&a,"capture_export_begin\t7\t3\t1\t0");
  app_capture_refresh(&a);
  app_session_refresh(&a);
  assert(a.running && a.capture_exporting);
  event(&a,"capture_export_data\t7\t0\tAQID");
  finish(&a,7,3);
  app_capture_refresh(&a);
  app_session_refresh(&a);
  assert(!a.running && a.capture_complete && removed==old_removed);
}

int main(void) {
  App a={.capture_token=1,.capture_buffered=true,.recording=true};
  event(&a,"capture_export_begin\t1\t6\t1\t0");
  assert(a.capture_exporting && !a.recording);
  event(&a,"capture_export_data\t1\t0\tAQID");
  a.exit_after_capture=a.exit_after_stop=true;
  finish(&a,1,3); /* A truncated transfer cannot claim a successful save. */
  assert(!a.capture_complete && !a.capture_exporting && removed==1);
  assert(!a.exit_after_capture && !a.exit_after_stop && a.notice && !a.capture_path[0]);
  event(&a,"capture_export_begin\t2\t6\t1\t0");
  event(&a,"capture_export_data\t2\t0\tAQID");
  event(&a,"capture_export_data\t2\t0\tAQID"); /* Repeated chunk is ACKed without another SD write. */
  assert(bytes==3);
  event(&a,"capture_export_data\t2\t3\tBAUG");
  finish(&a,2,6);
  assert(a.capture_complete && !a.capture_exporting && bytes==6 && removed==1);
  assert(!strcmp(command,"capture_export_ack\t2\t7"));
  event(&a,"capture_export_begin\t3\t3\t1\t0");
  a.exit_after_capture=true;fail_write=true;
  event(&a,"capture_export_data\t3\t0\tAQID");
  assert(!a.capture_complete && !a.capture_exporting && !a.exit_after_capture && removed==2);
  fail_write=false;
  a=(App){.capture_complete=true,.capture_token=4,.capture_path=CAPTURE_DIR "/capture-0000.pcapng"};
  fail_open=true;
  event(&a,"capture_export_begin\t5\t3\t1\t0");
  fail_open=false;
  assert(a.capture_complete && a.capture_token==4 && removed==2);
  assert(!strcmp(a.capture_path,CAPTURE_DIR "/capture-0000.pcapng"));
  failure_cases(false);
  failure_cases(true);
  puts("SD export verifies full length and retains failures before exit");
}
''')
            binary=folder/'export-test'
            subprocess.run(['cc','-std=c17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
                            '-I.','export_test.c','core/wire.c','core/capture_codec.c','core/pcap.c',
                            'capture/capture_export.c','capture/capture_record.c',
                            'session/session.c','ui/navigation.c','-o',str(binary)],cwd=folder,check=True)
            subprocess.run([str(binary)],check=True)

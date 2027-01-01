#include "../app.h"
#include "../core/capture_codec.h"
#include "../core/replay_file.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static bool active(const char *s) {
  return !strcmp(s,"connecting") || !strcmp(s,"discovering") || !strcmp(s,"setup") ||
      !strcmp(s,"sending") || !strcmp(s,"waiting");
}
void app_replay_close_upload(App *a) {
  if (!a->replay_upload) return;
  storage_file_close(a->replay_upload);
  storage_file_free(a->replay_upload);
  a->replay_upload=NULL;
}
void app_replay_clear_connections(App *a) {
  free(a->replay_connections); a->replay_connections=NULL;
  a->replay_connection_count=0; a->replay_connection_mask=0;
}
void app_replay_select_file(App *a, const char *path, const char *name, unsigned size, bool capture) {
  app_replay_close_upload(a);
  app_replay_clear_connections(a);
  a->replay_loaded=true; a->replay_size=size; a->replay_capture=capture;
  a->replay_prepared=false; a->replay_preparing=false;
  snprintf(a->replay_name,sizeof(a->replay_name),"%s",name);
  snprintf(a->replay_path,sizeof(a->replay_path),"%s",path);
  /* Selecting a file starts a new file -> scan -> target flow. A target from
   * another capture must never skip this step or receive the new commands. */
  a->replay_target=(Device){0}; a->replay_target_row=0;
  a->device_count=0; a->results_loaded=false;
  a->replay_error[0]=a->replay_state[0]=a->replay_id[0]=a->replay_token[0]=0;
  a->replay_step=a->replay_total=a->replay_stage=0; a->replay_command=0;
  a->replay_busy=a->replay_other=a->replay_cancel_pending=a->replay_uncertain=false;
}
static void error(App *a, const char *message) {
  if (a->online && a->replay_token[0] && (a->replay_preparing ||
      (a->replay_stage>0 && a->replay_stage<4))) {
    char command[80];
    snprintf(command,sizeof(command),"replay_upload_abort\t%s",a->replay_token);
    app_command(a,command);
  }
  app_replay_close_upload(a);
  if (a->replay_preparing) a->replay_prepared=false;
  app_replay_clear_connections(a);
  snprintf(a->replay_error, sizeof(a->replay_error), "%s", message);
  a->replay_busy=false; a->replay_stage=0; a->replay_command=0;
  a->replay_preparing=false;
  if (a->screen==ScreenReplayConnections) app_open(a,ScreenRemote);
}
static void send(App *a) {
  char command[640], encoded[513];
  if (a->replay_stage == 1) {
    if (a->replay_capture) {
      capture_base64((uint8_t *)a->replay_name,strlen(a->replay_name),encoded,sizeof(encoded));
      snprintf(command,sizeof(command),"replay_capture_begin\t%s\t%u\t%s",a->replay_token,a->replay_size,encoded);
    } else snprintf(command,sizeof(command),"replay_upload_begin\t%s\t%u",a->replay_token,a->replay_size);
  }
  else if (a->replay_stage == 2) {
    unsigned n=a->replay_size-a->replay_offset; if (n>384) n=384;
    uint8_t bytes[384];
    if (storage_file_read(a->replay_upload,bytes,n)!=n) { error(a,"Cannot read action file"); return; }
    capture_base64(bytes,n,encoded,sizeof(encoded));
    snprintf(command,sizeof(command),"replay_upload_chunk\t%s\t%u\t%s",a->replay_token,a->replay_offset,encoded);
  } else if (a->replay_stage == 3)
    snprintf(command,sizeof(command),"%s\t%s",a->replay_capture?"replay_capture_commit":"replay_upload_commit",a->replay_token);
  else if (a->replay_stage == 4)
    snprintf(command,sizeof(command),"replay_run\t%s\t%s\t%s",a->replay_id,a->replay_target.mac,a->replay_token);
  else if (a->replay_stage == 6)
    snprintf(command,sizeof(command),"replay_capture_select\t%s\t%u",a->replay_token,a->replay_connection);
  else return;
  a->replay_command=app_command(a,command); a->replay_at=furi_get_tick();
  if (!a->replay_command) error(a,"UART unavailable");
}
static void scan(App *a) {
  if (!a->online) { app_notice(a,"Connect the ESP32 and check UART setup."); return; }
  if (a->state>=3 || a->replay_busy) { app_notice(a,"Stop the active session before scanning."); return; }
  a->device_count=0; a->results_loaded=false; a->scan_active=true;
  a->scan_started=furi_get_tick(); a->scan_id=app_command(a,"scan");
  app_open(a,ScreenReplayDevices);
}
void app_replay_targets(App *a) {
  if (!a->results_loaded || !a->device_count) scan(a);
  else {
    app_open(a,ScreenReplayDevices);
    a->selected=a->replay_target_row<a->device_count?a->replay_target_row:0;
  }
}
void app_replay_import(App *a) {
  if (!a->online || !a->replay_capture_capable) {
    app_notice(a,"Connect an ESP32 with SD capture replay support."); return;
  }
  if (a->state>=3 || a->state==1 || a->recording || a->capture_exporting || a->replay_busy) {
    app_notice(a,"Stop the session and recording before opening a capture."); return;
  }
  app_replay_close_upload(a);
  app_replay_clear_connections(a);
  a->replay_prepared=false;
  a->replay_upload=storage_file_alloc(a->storage);
  if (!storage_file_open(a->replay_upload,a->replay_path,FSAM_READ,FSOM_OPEN_EXISTING)) {
    error(a,"Cannot open capture"); return;
  }
  uint64_t size=storage_file_size(a->replay_upload);
  if (size<24 || size>4U*1024*1024) { error(a,"Choose an HCI capture up to 4 MiB"); return; }
  a->replay_size=size; a->replay_offset=0;
  snprintf(a->replay_token,sizeof(a->replay_token),"c%08lx%08lx",(unsigned long)furi_hal_random_get(),(unsigned long)furi_get_tick());
  a->replay_id[0]=0; a->replay_error[0]=0;
  a->replay_connection_count=0; a->replay_connection_mask=0;
  a->device_count=0; a->results_loaded=false;
  a->replay_stage=1; a->replay_busy=true; a->replay_preparing=true;
  strcpy(a->replay_state,"importing"); app_open(a,ScreenRemote); send(a);
}
static void start(App *a) {
  if (a->replay_busy || a->replay_uncertain) return;
  if (!a->online) { app_notice(a,"Connect the ESP32 and check UART setup."); return; }
  if (!a->replay_capable) { app_notice(a,"Update ESP32 firmware to add replay support."); return; }
  if (a->state>=3 || a->state==1) { app_notice(a,"Stop the proxy or wait for scanning to finish."); return; }
  if (!a->replay_loaded) { a->replay_list_requested=true; return; }
  if (a->replay_capture && !a->replay_prepared) { app_replay_import(a); return; }
  if (!a->replay_target.mac[0]) { scan(a); return; }
  if (a->replay_capture) {
    snprintf(a->replay_id,sizeof(a->replay_id),"f%08lx%08lx",(unsigned long)furi_hal_random_get(),(unsigned long)furi_get_tick());
    a->replay_stage=4; a->replay_busy=true; a->replay_other=false;
    a->replay_error[0]=0; a->replay_cancel_pending=false; a->replay_step=a->replay_total=0;
    strcpy(a->replay_state,"sending"); send(a); return;
  }
  app_replay_close_upload(a);
  a->replay_upload=storage_file_alloc(a->storage);
  if (!storage_file_open(a->replay_upload,a->replay_path,FSAM_READ,FSOM_OPEN_EXISTING)) {
    error(a,"Cannot open action file"); return;
  }
  uint64_t size=storage_file_size(a->replay_upload);
  if (!size || size>REPLAY_FILE_MAX) { error(a,"Action must be 1 to 16 KB"); return; }
  a->replay_size=(unsigned)size;
  snprintf(a->replay_id,sizeof(a->replay_id),"f%08lx%08lx",(unsigned long)furi_hal_random_get(),(unsigned long)furi_get_tick());
  strcpy(a->replay_token,a->replay_id); strcpy(a->replay_state,"uploading");
  a->replay_error[0]=0; a->replay_other=false; a->replay_busy=true;
  a->replay_offset=0; a->replay_stage=1; a->replay_step=0; a->replay_total=0;
  a->replay_cancel_pending=false; send(a);
}
void app_replay_receive(App *a, WireKind kind, uint16_t id, char **f, size_t n) {
  if (!strcmp(f[0],"replay_capability") && n==2) { a->replay_capable=!strcmp(f[1],"replay_v1"); return; }
  if (!strcmp(f[0],"replay_capture_capability") && n==2) { a->replay_capture_capable=!strcmp(f[1],"pcap_v1"); return; }
  if (a->replay_preparing && n>=3 && !strcmp(f[1],a->replay_token)) {
    uint32_t value;
    if (!strcmp(f[0],"replay_capture_count") && n==3 && wire_number(f[2],DEVICE_COUNT,&value) && value) {
      app_replay_clear_connections(a);
      a->replay_connections=calloc(value,sizeof(*a->replay_connections));
      if (!a->replay_connections) { error(a,"Not enough memory for connection list"); return; }
      a->replay_connection_count=value;
    } else if (!strcmp(f[0],"replay_capture_connection") && n==5 && a->replay_connection_count &&
               wire_number(f[2],a->replay_connection_count-1,&value) && strlen(f[3])==17) {
      uint32_t frame;
      if (!wire_number(f[4],UINT32_MAX,&frame)) return;
      snprintf(a->replay_connections[value].mac,sizeof(a->replay_connections[value].mac),"%s",f[3]);
      a->replay_connections[value].frame=frame;
      a->replay_connection_mask|=UINT64_C(1)<<value;
    }
    return;
  }
  if (kind==WireReply && a->replay_command && id==a->replay_command) {
    a->replay_command=0;
    if (strcmp(f[0],"ok")) {
      if (a->replay_capture && (a->replay_stage==4 || a->replay_stage==6) && n>1 &&
          (!strcmp(f[1],"Replay file expired; reload capture") || !strcmp(f[1],"Invalid replay command"))) {
        a->replay_prepared=false; error(a,"Capture expired; press Replay to reload");
      } else error(a,n>1?f[1]:"Board rejected the action");
      return;
    }
    if (a->replay_stage==1) a->replay_stage=2;
    else if (a->replay_stage==2) {
      unsigned sent=a->replay_size-a->replay_offset; if (sent>384) sent=384;
      a->replay_offset+=sent;
      if (a->replay_offset==a->replay_size) { app_replay_close_upload(a); a->replay_stage=3; }
    } else if (a->replay_stage==3 && a->replay_capture) {
      if (!a->replay_connection_count || a->replay_connection_mask!=((UINT64_C(1)<<a->replay_connection_count)-1)) {
        error(a,"Connection list incomplete; reopen capture"); return;
      }
      a->replay_stage=0; a->replay_busy=false;
      if (a->replay_connection_count==1) {
        a->replay_connection=0; a->replay_stage=6; a->replay_busy=true;
      } else app_open(a,ScreenReplayConnections);
    } else if (a->replay_stage==3) a->replay_stage=4;
    else if (a->replay_stage==6) {
      app_replay_clear_connections(a);
      a->replay_prepared=true; a->replay_preparing=false;
      a->replay_stage=0; a->replay_busy=false; a->replay_state[0]=0;
      a->device_count=0; a->results_loaded=false;
      app_open(a,ScreenRemote);
      if (!a->replay_target.mac[0]) app_replay_targets(a);
    }
    else if (a->replay_stage==4) a->replay_stage=5;
    send(a);
  }
  if (strcmp(f[0],"replay_status") || n!=10) return;
  uint32_t boot=(uint32_t)strtoul(f[1],NULL,10);
  /* Recover a board-owned failure after reopening the app, before another file
   * is selected. Loading a new file still starts with its own empty result. */
  if (!a->replay_boot && !a->replay_loaded && !a->replay_stage &&
      !strcmp(f[3],"flipper") && f[4][0] && !strcmp(f[2],"failed")) {
    snprintf(a->replay_id,sizeof(a->replay_id),"%s",f[4]);
    snprintf(a->replay_name,sizeof(a->replay_name),"Previous replay");
  }
  if (a->replay_boot && boot!=a->replay_boot) {
    bool was_busy=a->replay_busy;
    a->replay_target=(Device){0}; a->replay_uncertain=false; a->replay_cancel_pending=false;
    a->device_count=0; a->results_loaded=false; a->results_id=0; a->scan_id=0;
    a->replay_prepared=false;
    error(a,was_busy?"Board restarted. Result unknown; scan again.":"Board restarted; scan again.");
    a->replay_id[0]=0;
  }
  a->replay_boot=boot; a->replay_connected=atoi(f[6])!=0;
  bool own=a->replay_id[0] && !strcmp(f[4],a->replay_id) && !strcmp(f[3],"flipper");
  if (own && a->replay_stage>=4) a->replay_command=0;
  if (own || (!a->replay_stage && active(f[2]))) {
    a->replay_other=!own;
    snprintf(a->replay_state,sizeof(a->replay_state),"%s",f[2]);
    snprintf(a->replay_error,sizeof(a->replay_error),"%s",f[9]);
    a->replay_step=(unsigned)atoi(f[7]); a->replay_total=(unsigned)atoi(f[8]);
    a->replay_busy=active(f[2]); a->replay_stage=a->replay_busy && own?5:0;
    a->replay_uncertain=false;
  } else if (!active(f[2]) && a->replay_other) { a->replay_other=false; a->replay_busy=false; }
  if (own && !a->replay_busy) a->replay_cancel_pending=false;
}
void app_replay_refresh(App *a) {
  uint32_t now=furi_get_tick();
  if (a->online && a->replay_capable && now-a->replay_poll>=furi_ms_to_ticks(500)) {
    a->replay_poll=now; app_command(a,"replay_status");
    if (a->replay_cancel_pending) {
      char command[80]; snprintf(command,sizeof(command),"replay_cancel\t%s",a->replay_id);
      app_command(a,command);
    }
  }
  if (a->replay_command && now-a->replay_at>furi_ms_to_ticks(4000)) {
    bool uncertain=!a->replay_preparing && a->replay_stage>=4;
    error(a,uncertain?"No reply; checking result. Do not repeat.":"File transfer interrupted; Replay to retry.");
    a->replay_uncertain=uncertain;
  }
}
bool app_replay_can_disconnect(const App *a) {
  return a->online && a->replay_connected && !a->replay_busy && !a->replay_uncertain;
}

bool app_replay_input(App *a, const InputEvent *e) {
  if (a->screen!=ScreenRemote && a->screen!=ScreenReplayDevices && a->screen!=ScreenReplayDetails &&
      a->screen!=ScreenReplayLibrary && a->screen!=ScreenReplayConnections) return false;
  if (a->replay_preparing && a->replay_busy) {
    if (e->key==InputKeyBack) {
      error(a,"Capture loading cancelled"); app_open(a,ScreenRemote);
    }
    return true;
  }
  if (a->screen==ScreenReplayConnections) {
    if (e->key==InputKeyBack) {
      char command[80]; snprintf(command,sizeof(command),"replay_upload_abort\t%s",a->replay_token);
      app_command(a,command); a->replay_preparing=false; a->replay_list_requested=true;
      app_replay_clear_connections(a);
    }
    else if (e->key==InputKeyOk) {
      a->replay_connection=a->selected; a->replay_stage=6; a->replay_busy=true;
      a->replay_preparing=true; a->replay_error[0]=0; send(a);
    } else if (e->key==InputKeyUp || e->key==InputKeyDown)
      a->selected=(a->selected+a->replay_connection_count+(e->key==InputKeyUp?-1:1))%a->replay_connection_count;
    return true;
  }
  if (a->screen==ScreenReplayLibrary) {
    unsigned rows=a->replay_action_count+1;
    if (e->key==InputKeyBack) {
      a->replay_library_row=a->selected;
      app_home_select(a,HomeRemote);
    } else if (e->key==InputKeyOk) {
      a->replay_library_row=a->selected;
      a->replay_load=a->selected<a->replay_action_count?a->selected+1:0;
      a->replay_browse=true;
    } else if (e->key==InputKeyUp || e->key==InputKeyDown)
      a->selected=(a->selected+rows+(e->key==InputKeyUp?-1:1))%rows;
    return true;
  }
  if (a->screen==ScreenReplayDetails) {
    if (e->key==InputKeyBack) app_open(a,ScreenRemote);
    else if (e->key==InputKeyOk) {
      if (a->page+1<a->page_count) a->page++;
      else {
        if (app_replay_can_disconnect(a)) app_command(a,"replay_disconnect");
        app_open(a,ScreenRemote);
      }
    }
    else if (e->key==InputKeyDown && a->page+1<a->page_count) a->page++;
    else if (e->key==InputKeyUp && a->page) a->page--;
    return true;
  }
  if (a->screen==ScreenReplayDevices) {
    if (e->key==InputKeyBack) { a->replay_target_row=a->selected; a->replay_list_requested=true; }
    else if (!a->online || a->scan_id || a->results_id || a->state==1) return true;
    else if (e->key==InputKeyRight) scan(a);
    else if (e->key==InputKeyOk) {
      if (!a->device_count) scan(a);
      else if (a->selected<a->device_count) {
        a->replay_target=a->devices[a->selected]; a->replay_target_row=a->selected;
        a->replay_error[0]=0; a->replay_state[0]=0; app_open(a,ScreenRemote);
      }
    } else if (a->device_count && (e->key==InputKeyUp || e->key==InputKeyDown))
      a->selected=(a->selected+a->device_count+(e->key==InputKeyUp?-1:1))%a->device_count;
    return true;
  }
  if (e->key==InputKeyRight || (e->key==InputKeyDown && a->replay_error[0])) {
    app_open(a,ScreenReplayDetails);
    return true;
  }
  if (a->replay_busy || a->replay_uncertain) {
    if (e->key==InputKeyBack) {
      if (a->replay_other || a->replay_cancel_pending) app_home_select(a,HomeRemote);
      else if (a->replay_stage>0 && a->replay_stage<4) { error(a,"Cancelled before replay"); }
      else { a->replay_cancel_pending=true; strcpy(a->replay_error,"Cancelling; waiting for board"); }
    }
    return true; /* OK never turns into Stop, including double taps. */
  }
  if (e->key==InputKeyBack) {
    if (a->replay_loaded && a->online && (!a->replay_capture || a->replay_prepared))
      app_replay_targets(a);
    else a->replay_list_requested=true;
  }
  else if (e->key==InputKeyLeft) a->replay_list_requested=true;
  else if (e->key==InputKeyOk) start(a);
  return true;
}

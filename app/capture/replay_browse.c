#include "../app.h"
#include "../core/replay_file.h"
#include "gattacker_icons.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { File *file; unsigned used, count; uint8_t bytes[256]; } FileReader;
static int next_byte(void *context) {
  FileReader *r=context;
  if (r->used==r->count) {
    r->count=storage_file_read(r->file,r->bytes,sizeof(r->bytes)); r->used=0;
    if (!r->count) return -1;
  }
  return r->bytes[r->used++];
}
static bool action_name(File *file, size_t size, char name[64]) {
  FileReader reader={.file=file};
  return replay_file_name_stream(next_byte,&reader,size,name);
}
static bool capture_file(const char *path) {
  const char *ext=strrchr(path,'.');
  return ext && (!strcmp(ext,".pcap") || !strcmp(ext,".pcapng"));
}
static void capture_name(const char *path, char name[64]) {
  const char *base=strrchr(path,'/'); base=base?base+1:path;
  snprintf(name,64,"%s",base);
  char *ext=strrchr(name,'.'); if (ext) *ext=0;
  for (char *c=name;*c;c++) if ((unsigned char)*c<32) *c=' ';
  if (!name[0]) strcpy(name,"Saved capture");
}

void app_replay_browse(App *a) {
  /* Consume a single request, even if a board transition prevents browsing. */
  furi_mutex_acquire(a->mutex,FuriWaitForever);
  unsigned load=a->replay_load;
  bool open_capture=a->replay_open_path;
  a->replay_browse=false;
  a->replay_load=0;
  a->replay_open_path=false;
  if (a->recording || a->capture_exporting || a->replay_busy || a->replay_uncertain ||
      (a->online && (a->state==1 || a->state>=3))) {
    app_notice(a,"Stop the active session before browsing replay files.");
    furi_mutex_release(a->mutex);
    return;
  }
  furi_mutex_release(a->mutex);
  view_port_enabled_set(a->viewport,false);
  storage_common_mkdir(a->storage,CAPTURE_DIR);
  storage_common_mkdir(a->storage,CAPTURE_DIR "/actions");
  bool native=!load && !open_capture;
  if (native) app_serial_pause_browser(a);
  DialogsApp *dialogs=native?furi_record_open(RECORD_DIALOGS):NULL;
  FuriString *path=furi_string_alloc_set(open_capture?a->capture_path:
      load?a->replay_action_paths[load-1]:a->replay_path[0]?a->replay_path:CAPTURE_DIR);
  DialogsFileBrowserOptions options;
  dialog_file_browser_set_basic_options(&options,".pcapng|.pcap|.json",&I_capture_10x10);
  options.base_path="/ext"; options.hide_ext=false;
  bool chosen=!native || dialog_file_browser_show(dialogs,path,path,&options);
  if (native) { furi_record_close(RECORD_DIALOGS); app_serial_resume_browser(a); }
  furi_mutex_acquire(a->mutex,FuriWaitForever);
  if (chosen) {
    File *file=storage_file_alloc(a->storage);
    char name[64];
    bool valid=false;
    if (storage_file_open(file,furi_string_get_cstr(path),FSAM_READ,FSOM_OPEN_EXISTING)) {
      uint64_t size=storage_file_size(file);
      bool pcap=capture_file(furi_string_get_cstr(path));
      if (pcap) capture_name(furi_string_get_cstr(path),name);
      if (size>=(pcap?24U:1U) && size<=(pcap?4U*1024*1024:REPLAY_FILE_MAX) &&
          strlen(furi_string_get_cstr(path))<sizeof(a->replay_path)) {
        valid=pcap || (!open_capture && action_name(file,(size_t)size,name));
        if (valid) app_replay_select_file(a,furi_string_get_cstr(path),name,(unsigned)size,pcap);
      }
    }
    storage_file_close(file); storage_file_free(file);
    if (!valid) {
      app_notice(a,"Choose an HCI PCAP/PCAPNG from 24 bytes to 4 MiB or an action up to 16 KiB. Path must fit 127 bytes.");
    } else {
      app_open(a,ScreenRemote);
      if (a->replay_capture) app_replay_import(a);
      else if (a->online && a->replay_capable && a->state<3) app_replay_targets(a);
    }
  }
  furi_string_free(path);
  furi_message_queue_reset(a->input);
  a->last_poll=0;
  furi_mutex_release(a->mutex);
  view_port_enabled_set(a->viewport,true);
}

void app_replay_list(App *a) {
  a->replay_list_requested=false;
  view_port_enabled_set(a->viewport,false);
  storage_common_mkdir(a->storage,CAPTURE_DIR);
  storage_common_mkdir(a->storage,CAPTURE_DIR "/actions");
  File *directory=storage_file_alloc(a->storage), *file=storage_file_alloc(a->storage);
  furi_mutex_acquire(a->mutex,FuriWaitForever);
  a->replay_action_count=0;
  if (storage_dir_open(directory,CAPTURE_DIR "/actions")) {
    FileInfo info; char filename[100], path[128];
    while (a->replay_action_count<16 && storage_dir_read(directory,&info,filename,sizeof(filename))) {
      size_t n=strlen(filename);
      bool pcap=capture_file(filename);
      if ((info.flags & FSF_DIRECTORY) || (!pcap && (n<5 || strcmp(filename+n-5,".json"))) ||
          !info.size || info.size>(pcap?4U*1024*1024:REPLAY_FILE_MAX)) continue;
      if (snprintf(path,sizeof(path),CAPTURE_DIR "/actions/%s",filename)>=(int)sizeof(path)) continue;
      if (!storage_file_open(file,path,FSAM_READ,FSOM_OPEN_EXISTING)) { storage_file_close(file); continue; }
      unsigned row=a->replay_action_count;
      if (pcap) capture_name(filename,a->replay_action_names[row]);
      if (pcap || action_name(file,info.size,a->replay_action_names[row])) {
        strcpy(a->replay_action_paths[row],path); a->replay_action_count++;
      }
      storage_file_close(file);
    }
  }
  storage_dir_close(directory);
  storage_file_free(file); storage_file_free(directory);
  /* Stable alphabetical names make it easy to find another button for the same device. */
  for (unsigned i=1;i<a->replay_action_count;i++) for (unsigned k=i;k>0 &&
      strcmp(a->replay_action_names[k-1],a->replay_action_names[k])>0;k--) {
    char temp[128];
    strcpy(temp,a->replay_action_names[k]); strcpy(a->replay_action_names[k],a->replay_action_names[k-1]); strcpy(a->replay_action_names[k-1],temp);
    strcpy(temp,a->replay_action_paths[k]); strcpy(a->replay_action_paths[k],a->replay_action_paths[k-1]); strcpy(a->replay_action_paths[k-1],temp);
  }
  app_open(a,ScreenReplayLibrary);
  a->selected=a->replay_library_row<=a->replay_action_count?a->replay_library_row:0;
  furi_message_queue_reset(a->input);
  furi_mutex_release(a->mutex);
  view_port_enabled_set(a->viewport,true);
}

#include "../app.h"
#include "../core/capture_name.h"
#include <gui/modules/text_input.h>
#include <gui/view_dispatcher.h>
#include <stdio.h>
#include <string.h>

typedef struct { App *app; ViewDispatcher *dispatcher; bool accepted; } RenameEditor;
static void accepted(void *context) {
  RenameEditor *e=context; e->accepted=true; view_dispatcher_stop(e->dispatcher);
}
static bool back(void *context) {
  RenameEditor *e=context; view_dispatcher_stop(e->dispatcher); return true;
}
static bool valid(const char *name, FuriString *error, void *context) {
  RenameEditor *e=context; char path[128];
  if (!capture_rename_path(e->app->capture_path,name,path)) {
    furi_string_set(error,"Use 1-63 characters. No path symbols or leading/trailing dots/spaces."); return false;
  }
  if (!strcmp(path,e->app->capture_path)) return true;
  FS_Error result=storage_common_stat(e->app->storage,path,NULL);
  if (result==FSE_NOT_EXIST) return true;
  furi_string_set(error,result==FSE_OK?"That name already exists. Choose another name.":"Cannot access the SD card.");
  return false;
}
void app_capture_rename(App *a) {
  a->capture_rename_requested=false;
  if (a->recording || a->capture_exporting || a->replay_busy || (a->online && a->state>=3)) {
    app_notice(a,"Stop the active session before renaming a capture."); return;
  }
  char name[64]; const char *leaf=strrchr(a->capture_path,'/'); leaf=leaf?leaf+1:a->capture_path;
  const char *ext=strrchr(leaf,'.'); size_t length=ext?(size_t)(ext-leaf):strlen(leaf);
  if (length>=sizeof(name)) length=sizeof(name)-1;
  memcpy(name,leaf,length); name[length]=0;
  view_port_enabled_set(a->viewport,false); app_serial_pause_browser(a);
  RenameEditor editor={.app=a,.dispatcher=view_dispatcher_alloc()};
  TextInput *input=text_input_alloc();
  text_input_set_header_text(input,"Rename capture"); text_input_set_minimum_length(input,1);
  text_input_set_result_callback(input,accepted,&editor,name,sizeof(name),true);
  text_input_set_validator(input,valid,&editor);
  view_dispatcher_set_event_callback_context(editor.dispatcher,&editor);
  view_dispatcher_set_navigation_event_callback(editor.dispatcher,back);
  view_dispatcher_add_view(editor.dispatcher,0,text_input_get_view(input));
  view_dispatcher_attach_to_gui(editor.dispatcher,a->gui,ViewDispatcherTypeFullscreen);
  view_dispatcher_switch_to_view(editor.dispatcher,0); view_dispatcher_run(editor.dispatcher);
  view_dispatcher_remove_view(editor.dispatcher,0); view_dispatcher_free(editor.dispatcher); text_input_free(input);
  if (editor.accepted) {
    char path[128]; FuriString *error=furi_string_alloc();
    if (!valid(name,error,&editor) || !capture_rename_path(a->capture_path,name,path)) app_notice(a,furi_string_get_cstr(error));
    else if (strcmp(path,a->capture_path)) {
      FS_Error result=storage_common_rename(a->storage,a->capture_path,path);
      if (result!=FSE_OK) app_notice(a,storage_error_get_desc(result));
      else {
        if (!strcmp(a->replay_path,a->capture_path)) {
          snprintf(a->replay_path,sizeof(a->replay_path),"%s",path);
          if (a->replay_capture) snprintf(a->replay_name,sizeof(a->replay_name),"%s",name);
        }
        snprintf(a->capture_path,sizeof(a->capture_path),"%s",path);
      }
    }
    furi_string_free(error);
  }
  app_serial_resume_browser(a); furi_message_queue_reset(a->input);
  view_port_enabled_set(a->viewport,true);
}

#include "ui.h"
#include <stdio.h>
#include <string.h>
static const char *progress(const App *a) {
  if (a->replay_error[0]) return a->replay_error;
  if (!a->online) return "No board link";
  if (!a->replay_capable) return "Update ESP32 firmware";
  if (a->replay_other) return "Web replay in progress";
  if (a->replay_preparing) return a->replay_stage==6?"Reading sequence...":"Loading capture...";
  if (a->state>=3) return "Stop proxy to replay";
  if (!strcmp(a->replay_state,"uploading")) return "Loading action...";
  if (!strcmp(a->replay_state,"completed")) return "Sequence completed";
  if (!strcmp(a->replay_state,"connecting")) return "Connecting...";
  if (!strcmp(a->replay_state,"discovering")) return "Discovering services...";
  if (!strcmp(a->replay_state,"setup")) return "Preparing device...";
  if (!strcmp(a->replay_state,"waiting")) return "Waiting for reply...";
  if (!strcmp(a->replay_state,"sending")) return "Replaying...";
  if (!a->replay_loaded) return "Open an action from SD";
  if (!a->replay_target.mac[0]) return "Choose a device";
  return "No replay yet";
}
void app_replay_draw(Canvas *c, App *a) {
  if (a->screen==ScreenReplayConnections) {
    unsigned first=a->selected/2*2;
    for (unsigned n=0;a->replay_connections && n<2 && first+n<a->replay_connection_count;n++) {
      unsigned row=first+n;
      char label[48];
      snprintf(label,sizeof(label),"Connection %u / #%lu",row+1,(unsigned long)a->replay_connections[row].frame);
      ui_card(c,14+n*19,19,row==a->selected);
      ui_fit(c,3,22+n*19,120,label);
      ui_fit(c,3,31+n*19,120,a->replay_connections[row].mac); canvas_set_color(c,ColorBlack);
    }
    ui_footer(c,"Files",a->replay_busy?"Reading...":"Choose",a->selected,a->replay_connection_count);
    return;
  }
  if (a->screen==ScreenReplayLibrary) {
    unsigned first=a->selected/3*3, rows=a->replay_action_count+1;
    for (unsigned n=0;n<3 && first+n<rows;n++) {
      unsigned row=first+n;
      ui_card(c,14+n*13,13,row==a->selected);
      ui_fit(c,4,24+n*13,118,row<a->replay_action_count?a->replay_action_names[row]:"Open capture / action...");
      canvas_set_color(c,ColorBlack);
    }
    ui_scroll(c,first,rows,3); ui_footer(c,"Home","Open",a->selected,rows);
    return;
  }
  if (a->screen==ScreenReplayDevices) {
    ui_devices(c,a);
    return;
  }
  if (a->screen==ScreenReplayDetails) {
    char text[512], step[40]="";
    bool disconnect=app_replay_can_disconnect(a);
    if (a->replay_total) snprintf(step,sizeof(step),"Step %u of %u\n",a->replay_step,a->replay_total);
    snprintf(text,sizeof(text),"%s%s\n%s\n%s\n%s\n%s\nRight on device list: rescan%s",
      step,progress(a),a->replay_name,a->replay_target.mac,a->replay_path,
      "Completed means all recorded steps finished. Check the device for its actual state.",
      disconnect?"\nOK: disconnect device":"");
    a->page_count=ui_text(c,text,a->page);
    if (a->page>=a->page_count) {
      a->page=a->page_count-1;
      ui_text(c,text,a->page);
    }
    ui_footer(c,"Remote",a->page+1<a->page_count?"Next":disconnect?"Disconnect":"Back",a->page,a->page_count);
    return;
  }
  char target[64];
  snprintf(target,sizeof(target),"To: %s",a->replay_target.mac[0]?
      (a->replay_target.name[0]?a->replay_target.name:"Unnamed"):"choose device");
  ui_fit(c,3,22,122,target);
  ui_fit(c,3,32,122,a->replay_target.mac[0]?a->replay_target.mac:"");
  ui_fit(c,3,42,122,a->replay_cancel_pending?"Cancelling...":
         a->replay_uncertain?"Checking: press Down":a->replay_error[0]?"Error: press Down":progress(a));
  if (a->replay_busy) {
    canvas_draw_rframe(c,3,44,121,5,1);
    unsigned width=a->replay_preparing && a->replay_size?118*a->replay_offset/a->replay_size:
        a->replay_total?118*a->replay_step/a->replay_total:12;
    if(width>118)width=118;
    if(width)canvas_draw_box(c,4,45,width,3);
  } else {
    if (!a->replay_uncertain) canvas_draw_str(c,3,52,"< Files");
    canvas_draw_str_aligned(c,124,52,AlignRight,AlignBottom,"Details >");
  }
  bool pending=a->replay_busy || a->replay_uncertain;
  bool targets=a->replay_loaded && a->online && (!a->replay_capture || a->replay_prepared);
  const char *back=pending?(a->replay_other || a->replay_cancel_pending?"Home":"Cancel"):
                            targets?"Targets":"Files";
  const char *action=pending?"":a->replay_capture && !a->replay_prepared?"Reload":
                     a->replay_target.mac[0]?"Replay":"Choose";
  ui_footer(c,back,action,0,0);
}

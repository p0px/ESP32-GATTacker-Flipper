"""Check production footer geometry and complete text pagination with a host canvas."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class LayoutTest(unittest.TestCase):
    def test_footer_and_paging(self):
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            source = (ROOT / 'app/ui/ui_layout.c').read_text().replace('#include "ui.h"', '#include "canvas.h"')
            (folder / 'layout.c').write_text(source)
            (folder / 'canvas.h').write_text(r'''
#include <stdbool.h>
#include <stddef.h>
typedef void Canvas;
typedef int UiIcon;
typedef struct {bool notice, recording, online;} App;
enum {ColorBlack,ColorWhite,FontPrimary,FontSecondary,AlignRight,AlignBottom,UiWarning,UiLink,UiPlug};
unsigned canvas_string_width(Canvas *,const char *);
void canvas_draw_str(Canvas *,int,int,const char *);
void canvas_draw_str_aligned(Canvas *,int,int,int,int,const char *);
void canvas_draw_box(Canvas *,int,int,int,int);
#define canvas_set_color(...) ((void)0)
#define canvas_set_font(...) ((void)0)
#define canvas_draw_line(...) ((void)0)
#define canvas_draw_rframe(...) ((void)0)
#define canvas_draw_dot(...) ((void)0)
#define canvas_draw_disc(...) ((void)0)
#define canvas_draw_rbox(...) ((void)0)
#define ui_icon(...) ((void)0)
void ui_footer(Canvas *,const char *,const char *,unsigned,unsigned);
unsigned ui_text(Canvas *,const char *,unsigned);
''')
            (folder / 'test.c').write_text(r'''
#include "canvas.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned ink[128], max_y, drawn;
static char text[1024];
unsigned canvas_string_width(Canvas *c,const char *s) {
  (void)c; unsigned width=0;
  for (;*s;s++) width+=*s=='i'||*s=='l'?2:*s=='W'?7:5;
  return width;
}
void canvas_draw_box(Canvas *c,int x,int y,int w,int h) {
  (void)c;
  if(x==0 && y==55 && w==128 && h==9) memset(ink,0,sizeof(ink));
}
void canvas_draw_str(Canvas *c,int x,int y,const char *s) {
  unsigned width=canvas_string_width(c,s);
  assert(x>=0 && (unsigned)x+width<=128);
  if(y==63) for(unsigned i=x;i<(unsigned)x+width;i++) assert(++ink[i]==1);
  else { assert(y<=52); drawn++; if((unsigned)y>max_y) max_y=y; strcat(text,s); }
}
void canvas_draw_str_aligned(Canvas *c,int x,int y,int h,int v,const char *s) {
  (void)h;(void)v; canvas_draw_str(c,x-canvas_string_width(c,s),y,s);
}
int main(void) {
  ui_footer(NULL,"Remote","Disconnect",3,4);
  ui_footer(NULL,"Back","Use as remote",49,50);
  ui_footer(NULL,"Session","Reading...",0,0);
  const char *message="First line\nSecond line\nThird line\nFourth line\nFifth line\nFinal error detail";
  unsigned pages=ui_text(NULL,message,0);
  assert(pages==2 && drawn==4 && !strstr(text,"Final"));
  text[0]=0; drawn=0; max_y=0;
  assert(ui_text(NULL,message,1)==2 && drawn==2 && strstr(text,"Final error detail"));
  puts("Footer columns and complete text pages passed");
}
''')
            binary = folder / 'layout-test'
            subprocess.run(['cc','-std=c17','-Wall','-Wextra','-Werror','-Wno-unused-parameter',
                            '-fsanitize=address,undefined','layout.c','test.c','-o',str(binary)],cwd=folder,check=True)
            subprocess.run([str(binary)],check=True)

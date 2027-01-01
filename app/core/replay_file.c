#include "replay_file.h"
#include <stdint.h>
#include <string.h>

typedef struct {
  ReplayFileRead read;
  void *context;
  size_t remaining;
  int pending;
  bool failed;
} Cursor;
static int peek(Cursor *s) {
  if (s->pending == -2) {
    if (!s->remaining) return -1;
    s->remaining--;
    s->pending=s->read(s->context);
    if (s->pending<=0 || s->pending>255) { s->failed=true; s->pending=-1; }
  }
  return s->pending;
}
static int take(Cursor *s) { int c=peek(s); s->pending=-2; return c; }
static int hex(int c) {
  return c >= '0' && c <= '9' ? c-'0' : c >= 'a' && c <= 'f' ? c-'a'+10 :
      c >= 'A' && c <= 'F' ? c-'A'+10 : -1;
}
static void whitespace(Cursor *s) {
  int c;
  while ((c=peek(s))==' ' || c=='\n' || c=='\r' || c=='\t') take(s);
}
static bool string(Cursor *s, char *out, size_t cap) {
  size_t used=0;
  if (take(s)!='"') return false;
  int next;
  while ((next=take(s))>=0) {
    uint32_t c=(uint32_t)next;
    if (c=='"') { if (out) out[used]=0; return true; }
    if (c<32) return false;
    bool unicode=false;
    if (c=='\\') {
      next=take(s); if (next<0) return false;
      c=(uint32_t)next;
      if (c=='u') {
        unicode=true; c=0;
        for (unsigned i=0;i<4;i++) { int h=hex(take(s)); if (h<0) return false; c=c*16+h; }
        if (!c || (c>=0xd800 && c<=0xdfff)) return false;
      } else if (c!='"' && c!='\\' && c!='/') {
        if (!strchr("bfnrt",(int)c)) return false;
        c=' ';
      }
    }
    if (out) {
      unsigned bytes=unicode && c>0x7ff?3:unicode && c>0x7f?2:1;
      if (used+bytes>=cap) return false;
      if (bytes==3) out[used++]=0xe0|(c>>12);
      if (bytes>=2) out[used++]=bytes==2?0xc0|(c>>6):0x80|((c>>6)&63);
      out[used++]=bytes==1?c:0x80|(c&63);
    }
  }
  return false;
}
bool replay_file_name_stream(ReplayFileRead read, void *context, size_t n, char name[64]) {
  if (!read || !n || n>REPLAY_FILE_MAX) return false;
  Cursor s={.read=read,.context=context,.remaining=n,.pending=-2};
  unsigned depth=0; bool found=false;
  int c;
  while ((c=peek(&s))>=0) {
    if (c=='"') {
      char key[64];
      if (!string(&s,depth==1?key:NULL,sizeof(key))) return false;
      whitespace(&s);
      if (depth==1 && peek(&s)==':' && !strcmp(key,"name")) {
        take(&s); whitespace(&s);
        if (found || !string(&s,name,64) || !name[0]) return false;
        found=true;
      }
    } else {
      take(&s);
      if (c=='{' || c=='[') { if (++depth>8) return false; }
      else if (c=='}' || c==']') { if (!depth) return false; depth--; }
    }
  }
  return found && !depth && !s.failed;
}
static int memory_read(void *context) {
  const unsigned char **next=context;
  return *(*next)++;
}
bool replay_file_name(const char *s, size_t n, char name[64]) {
  if (!s) return false;
  const unsigned char *next=(const unsigned char *)s;
  return replay_file_name_stream(memory_read,&next,n,name);
}

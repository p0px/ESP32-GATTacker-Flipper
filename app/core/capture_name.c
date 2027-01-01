#include "capture_name.h"
#include <stdio.h>
#include <string.h>

bool capture_rename_path(const char *old_path, const char *name, char result[128]) {
  if (!old_path || strncmp(old_path,"/ext/",5) || !name) return false;
  size_t n=strlen(name);
  if (!n || n>63 || name[0]=='.' || name[0]==' ' || name[n-1]==' ' || name[n-1]=='.') return false;
  for (size_t i=0;i<n;i++) if ((unsigned char)name[i]<32 || name[i]==127 || strchr("/\\:*?\"<>|",name[i])) return false;
  const char *leaf=strrchr(old_path,'/'), *ext=strrchr(old_path,'.');
  if (!leaf || !ext || ext<=leaf || (strcmp(ext,".pcapng") && strcmp(ext,".pcap") && strcmp(ext,".tsv"))) return false;
  size_t folder=leaf-old_path+1;
  if (folder+n+strlen(ext)>=128) return false;
  memcpy(result,old_path,folder);
  snprintf(result+folder,128-folder,"%s%s",name,ext);
  return true;
}

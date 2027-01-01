#pragma once
#include <stdbool.h>
#include <stddef.h>
#define REPLAY_FILE_MAX 16384
/* Extract display metadata only. The board validates the complete profile before use. */
bool replay_file_name(const char *text, size_t size, char name[64]);
typedef int (*ReplayFileRead)(void *context);
bool replay_file_name_stream(ReplayFileRead read, void *context, size_t size, char name[64]);

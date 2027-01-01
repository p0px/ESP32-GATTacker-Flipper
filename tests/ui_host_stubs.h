#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef void Canvas;
typedef void DialogsApp;
typedef void Expansion;
typedef void File;
typedef void FuriHalSerialHandle;
typedef void FuriMessageQueue;
typedef void FuriMutex;
typedef void FuriStreamBuffer;
typedef void Gui;
typedef void Storage;
typedef void ViewPort;
typedef enum {InputTypePress, InputTypeRelease, InputTypeShort, InputTypeRepeat} InputType;
typedef enum {InputKeyUp, InputKeyDown, InputKeyRight, InputKeyLeft,
              InputKeyOk, InputKeyBack} InputKey;
typedef struct { InputType type; InputKey key; } InputEvent;
uint32_t furi_get_tick(void);
uint32_t furi_hal_random_get(void);
uint32_t furi_ms_to_ticks(uint32_t milliseconds);
enum { FSAM_READ, FSOM_OPEN_EXISTING };
File *storage_file_alloc(Storage *storage);
void storage_file_free(File *file);
bool storage_file_open(File *file, const char *path, int mode, int flags);
bool storage_file_close(File *file);
uint64_t storage_file_size(File *file);
uint16_t storage_file_read(File *file, void *buffer, uint16_t size);

/* Exercise the real file picker handoff with an in-memory selection. */
typedef struct { char value[256]; } FuriString;
typedef struct { const char *base_path; bool hide_ext; } DialogsFileBrowserOptions;
typedef struct { unsigned flags, size; } FileInfo;
enum { FSF_DIRECTORY, FuriWaitForever, FuriStatusOk };
#define RECORD_DIALOGS "dialogs"
#define furi_record_open(name) NULL
#define furi_record_close(name) ((void)0)
static inline int furi_mutex_acquire(FuriMutex *mutex, unsigned timeout) {
  (void)mutex; (void)timeout;
  return FuriStatusOk;
}
#define furi_mutex_release(mutex) ((void)0)
#define furi_message_queue_reset(queue) ((void)0)
#define furi_message_queue_put(queue, event, timeout) ((void)(queue))
#define view_port_enabled_set(view, enabled) ((void)0)
#define storage_common_mkdir(storage, path) ((void)0)
#define storage_dir_open(directory, path) false
#define storage_dir_read(directory, info, name, size) false
#define storage_dir_close(directory) ((void)0)
#define dialog_file_browser_set_basic_options(options, filter, icon) ((void)(icon))
FuriString *furi_string_alloc_set(const char *path);
#define furi_string_get_cstr(s) ((s)->value)
#define furi_string_free(s) ((void)0)
bool dialog_file_browser_show(DialogsApp *, FuriString *, FuriString *, DialogsFileBrowserOptions *);

/* Collect text from production renderers, ignoring non-text primitives. */
enum { ColorBlack, ColorWhite, FontPrimary, FontSecondary, AlignCenter, AlignRight, AlignBottom };
void canvas_clear(Canvas *);
void canvas_draw_str(Canvas *, int x, int y, const char *);
unsigned canvas_string_width(Canvas *, const char *);
#define canvas_draw_str_aligned(c,x,y,h,v,s) canvas_draw_str(c,x,y,s)
static inline void ignore_primitive(Canvas *c, ...) { (void)c; }
#define canvas_set_color ignore_primitive
#define canvas_set_font ignore_primitive
#define canvas_draw_box ignore_primitive
#define canvas_draw_circle ignore_primitive
#define canvas_draw_disc ignore_primitive
#define canvas_draw_dot ignore_primitive
#define canvas_draw_frame ignore_primitive
#define canvas_draw_line ignore_primitive
#define canvas_draw_rbox ignore_primitive
#define canvas_draw_rframe ignore_primitive

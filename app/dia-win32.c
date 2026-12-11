/* Dia Remastered -- start-up help for Windows
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 */

/*
 * On Windows Dia is a windows program: started from the Explorer or a
 * shortcut it has neither a console nor a standard error, so whatever
 * GLib, GTK or Dia had to say went nowhere, and a crash just made the
 * window vanish. Here
 *
 *  - every message also goes to dia-remastered.log in the temporary
 *    folder; the one of the run before is kept as
 *    dia-remastered-previous.log,
 *  - typed into a console (cmd.exe, PowerShell) the output of --help,
 *    --version or an export shows up there,
 *  - a crash or a fatal error ends with a message that names the log,
 *    and the log tells where it happened: the functions on the stack,
 *    and the DLLs that came from outside Dia and Windows.
 */

#include "config.h"

#include <glib.h>
#include <glib/gi18n-lib.h>
#include <gtk/gtk.h>

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>

#include "app_procs.h"
#include "dia-version-info.h"
#include "message.h"
#include "dia-win32.h"

#define LOG_NAME "dia-remastered.log"
#define LOG_PREVIOUS_NAME "dia-remastered-previous.log"
#define MAX_FRAMES 40
/* "libdia.dll!data_string+0x1f (libdia.dll+0x1a2b3)" */
#define DESCRIPTION_SIZE 1024
/* dia.exe started again, to show the message of one that has to stop */
#define STOP_MESSAGE_ARGUMENT "--show-stop-message"
#define STOP_MESSAGE_VARIABLE L"DIA_STOP_MESSAGE"

static HANDLE log_file = INVALID_HANDLE_VALUE;
/* where g_print () and messages go besides the log, if anywhere */
static HANDLE out_handle = NULL;
static HANDLE err_handle = NULL;
/* borrowed from the console Dia was started from */
static gboolean own_console = FALSE;
/* only one report, whatever happens while it is written */
static volatile LONG stopping = 0;
/* the thread that writes the report */
static volatile DWORD reporter = 0;
/* %USERPROFILE% in UTF-8: the log says so instead of the user's name */
static char *profile_utf8 = NULL;
/* the log follows the start, step by step */
static gboolean trace_start = FALSE;
static gboolean verbose = FALSE;
static gboolean ui_started = FALSE;


static gboolean
handle_usable (HANDLE handle)
{
  return handle != NULL &&
         handle != INVALID_HANDLE_VALUE &&
         GetFileType (handle) != FILE_TYPE_UNKNOWN;
}


/* UTF-8 to a console, pipe or file */
static void
write_to (HANDLE handle, const char *text)
{
  DWORD mode, written;
  int len;

  if (handle == NULL || handle == INVALID_HANDLE_VALUE || text == NULL) {
    return;
  }

  len = strlen (text);
  if (len == 0) {
    return;
  }

  if (GetConsoleMode (handle, &mode)) {
    /* A console shows UTF-16, UTF-8 only with the right code page. Lines
     * of a crash report go without the heap, it may be what broke. */
    wchar_t line[1024];
    int n = MultiByteToWideChar (CP_UTF8, 0, text, len, NULL, 0);
    wchar_t *wide = n <= (int) G_N_ELEMENTS (line) ? line :
                    malloc (n * sizeof (wchar_t));

    if (n > 0 && wide != NULL) {
      MultiByteToWideChar (CP_UTF8, 0, text, len, wide, n);
      WriteConsoleW (handle, wide, n, &written, NULL);
      if (wide != line) {
        free (wide);
      }
      return;
    }
  }

  WriteFile (handle, text, len, &written, NULL);
}


static void
log_text (const char *text)
{
  write_to (log_file, text);
}


static void
log_line (const char *text)
{
  log_text (text);
  log_text ("\r\n");
}


static void
console_line (const char *text)
{
  if (err_handle != NULL) {
    write_to (err_handle, text);
    write_to (err_handle, "\n");
  }
}


/* to the log, and to the console or standard error if there is one */
static void
report_line (const char *text)
{
  log_line (text);
  console_line (text);
}


static gboolean
is_profile_at (const char *text, size_t len)
{
  for (size_t i = 0; i < len; i++) {
    char a = text[i] == '/' ? '\\' : text[i];
    char b = profile_utf8[i] == '/' ? '\\' : profile_utf8[i];

    if (a == 0 || g_ascii_tolower (a) != g_ascii_tolower (b)) {
      return FALSE;
    }
  }

  return TRUE;
}


/* Messages name files, the user's name is part of their paths */
static char *
hide_profile (const char *text)
{
  GString *hidden;
  size_t len = profile_utf8 ? strlen (profile_utf8) : 0;

  if (len < 4) {
    return g_strdup (text);
  }

  hidden = g_string_sized_new (strlen (text));
  while (*text != 0) {
    if (is_profile_at (text, len)) {
      g_string_append (hidden, "%USERPROFILE%");
      text += len;
    } else {
      g_string_append_c (hidden, *text++);
    }
  }

  return g_string_free (hidden, FALSE);
}


/* The user's name is part of many paths: the log says %USERPROFILE% */
static void
path_for_log (const wchar_t *path, char *out, size_t size)
{
  wchar_t profile[MAX_PATH];
  DWORD n = GetEnvironmentVariableW (L"USERPROFILE", profile, MAX_PATH);
  const char *prefix = "";

  if (n > 0 && n < MAX_PATH && _wcsnicmp (path, profile, n) == 0) {
    prefix = "%USERPROFILE%";
    path += n;
  }

  n = g_strlcpy (out, prefix, size);
  if (n < size &&
      WideCharToMultiByte (CP_UTF8, 0, path, -1, out + n, size - n, NULL, NULL) == 0) {
    g_strlcpy (out + n, "?", size - n);
  }
}


static gboolean
has_prefix (const wchar_t *path, const wchar_t *prefix)
{
  size_t len = wcslen (prefix);

  return len > 0 && _wcsnicmp (path, prefix, len) == 0;
}


/* Dia's folder: where bin\dia.exe is */
static void
get_dia_folder (wchar_t *folder, DWORD size)
{
  wchar_t *slash;

  if (GetModuleFileNameW (NULL, folder, size) == 0) {
    folder[0] = 0;
    return;
  }

  for (int i = 0; i < 2; i++) {
    slash = wcsrchr (folder, L'\\');
    if (slash) {
      *slash = 0;
    }
  }
}


/* ---------------------------------------------------------------- */
/* Names for addresses                                              */
/* ---------------------------------------------------------------- */

/* The symbol table of the file: has the static functions too. Dia's own
 * programs and plug-ins keep it (build-aux/windows/bundle.sh). */
static gboolean
find_symbol_in_file (const wchar_t *file,
                     DWORD          rva,
                     char          *name,
                     size_t         size,
                     DWORD         *displacement)
{
  HANDLE handle;
  HANDLE mapping;
  const BYTE *base;
  LARGE_INTEGER file_size;
  gboolean found = FALSE;

  handle = CreateFileW (file, GENERIC_READ,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        NULL, OPEN_EXISTING, 0, NULL);
  if (handle == INVALID_HANDLE_VALUE) {
    return FALSE;
  }

  if (!GetFileSizeEx (handle, &file_size) ||
      file_size.QuadPart < (LONGLONG) sizeof (IMAGE_DOS_HEADER)) {
    CloseHandle (handle);
    return FALSE;
  }

  mapping = CreateFileMappingW (handle, NULL, PAGE_READONLY, 0, 0, NULL);
  base = mapping ? MapViewOfFile (mapping, FILE_MAP_READ, 0, 0, 0) : NULL;

  if (base != NULL) {
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *) base;
    ULONGLONG end = file_size.QuadPart;

    if (dos->e_magic == IMAGE_DOS_SIGNATURE &&
        dos->e_lfanew > 0 &&
        (ULONGLONG) dos->e_lfanew + sizeof (IMAGE_NT_HEADERS) <= end) {
      const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *) (base + dos->e_lfanew);
      const IMAGE_FILE_HEADER *header = &nt->FileHeader;
      const IMAGE_SECTION_HEADER *sections = IMAGE_FIRST_SECTION (nt);
      ULONGLONG symbols = header->PointerToSymbolTable;
      ULONGLONG count = header->NumberOfSymbols;
      ULONGLONG strings = symbols + count * IMAGE_SIZEOF_SYMBOL;

      if (nt->Signature == IMAGE_NT_SIGNATURE &&
          (const BYTE *) (sections + header->NumberOfSections) <= base + end &&
          symbols > 0 && count > 0 && strings + 4 <= end) {
        DWORD strings_size = *(const DWORD *) (base + strings);
        const IMAGE_SYMBOL *best = NULL;
        DWORD best_rva = 0;

        for (ULONGLONG i = 0; i < count; i++) {
          const IMAGE_SYMBOL *symbol =
            (const IMAGE_SYMBOL *) (base + symbols + i * IMAGE_SIZEOF_SYMBOL);

          /* functions, global or static */
          if (symbol->SectionNumber > 0 &&
              symbol->SectionNumber <= header->NumberOfSections &&
              (symbol->Type & 0x30) == (IMAGE_SYM_DTYPE_FUNCTION << 4) &&
              (symbol->StorageClass == IMAGE_SYM_CLASS_EXTERNAL ||
               symbol->StorageClass == IMAGE_SYM_CLASS_STATIC)) {
            DWORD symbol_rva = sections[symbol->SectionNumber - 1].VirtualAddress +
                               symbol->Value;

            if (symbol_rva <= rva && (best == NULL || symbol_rva >= best_rva)) {
              best = symbol;
              best_rva = symbol_rva;
            }
          }
          i += symbol->NumberOfAuxSymbols;
        }

        if (best != NULL) {
          if (best->N.Name.Short == 0) {
            if (best->N.Name.Long < strings_size &&
                strings + strings_size <= end) {
              g_strlcpy (name, (const char *) base + strings + best->N.Name.Long, size);
              found = TRUE;
            }
          } else {
            char short_name[9] = { 0 };

            memcpy (short_name, best->N.ShortName, 8);
            g_strlcpy (name, short_name, size);
            found = TRUE;
          }
          *displacement = rva - best_rva;
        }
      }
    }
    UnmapViewOfFile (base);
  }

  if (mapping) {
    CloseHandle (mapping);
  }
  CloseHandle (handle);

  return found;
}


/* What a module exports: names in Windows' and GTK's DLLs */
static gboolean
find_exported_symbol (HMODULE  module,
                      DWORD    rva,
                      char    *name,
                      size_t   size,
                      DWORD   *displacement)
{
  const BYTE *base = (const BYTE *) module;
  const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *) base;
  const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *) (base + dos->e_lfanew);
  const IMAGE_DATA_DIRECTORY *directory =
    &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
  const IMAGE_EXPORT_DIRECTORY *exports;
  const DWORD *functions;
  const DWORD *names;
  const WORD *ordinals;
  const char *best = NULL;
  DWORD best_rva = 0;

  if (directory->VirtualAddress == 0 || directory->Size == 0) {
    return FALSE;
  }

  exports = (const IMAGE_EXPORT_DIRECTORY *) (base + directory->VirtualAddress);
  functions = (const DWORD *) (base + exports->AddressOfFunctions);
  names = (const DWORD *) (base + exports->AddressOfNames);
  ordinals = (const WORD *) (base + exports->AddressOfNameOrdinals);

  for (DWORD i = 0; i < exports->NumberOfNames; i++) {
    DWORD function_rva;

    if (ordinals[i] >= exports->NumberOfFunctions) {
      continue;
    }
    function_rva = functions[ordinals[i]];
    /* forwarded to another DLL */
    if (function_rva >= directory->VirtualAddress &&
        function_rva < directory->VirtualAddress + directory->Size) {
      continue;
    }
    if (function_rva <= rva && (best == NULL || function_rva >= best_rva)) {
      best = (const char *) (base + names[i]);
      best_rva = function_rva;
    }
  }

  if (best == NULL) {
    return FALSE;
  }

  g_strlcpy (name, best, size);
  *displacement = rva - best_rva;

  return TRUE;
}


/* "libdia.dll!data_string+0x1f (libdia.dll+0x1a2b3)" or at least
 * "libdia.dll+0x1a2b3" */
static void
describe_address (const void *address, char *out, size_t size)
{
  HMODULE module = NULL;
  wchar_t path[MAX_PATH];
  char name[256];
  DWORD displacement = 0;
  DWORD rva;
  const wchar_t *file;
  char file_utf8[MAX_PATH];

  if (!GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR) address, &module) ||
      GetModuleFileNameW (module, path, MAX_PATH) == 0) {
    snprintf (out, size, "%p", address);
    return;
  }

  file = wcsrchr (path, L'\\');
  file = file ? file + 1 : path;
  if (WideCharToMultiByte (CP_UTF8, 0, file, -1, file_utf8, sizeof (file_utf8), NULL, NULL) == 0) {
    g_strlcpy (file_utf8, "?", sizeof (file_utf8));
  }

  rva = (DWORD) ((const BYTE *) address - (const BYTE *) module);

  if (find_symbol_in_file (path, rva, name, sizeof (name), &displacement) ||
      find_exported_symbol (module, rva, name, sizeof (name), &displacement)) {
    snprintf (out, size, "%s!%s+0x%lx (%s+0x%lx)",
              file_utf8, name, (unsigned long) displacement,
              file_utf8, (unsigned long) rva);
  } else {
    snprintf (out, size, "%s+0x%lx", file_utf8, (unsigned long) rva);
  }
}


static gboolean
read_pointer (ULONG_PTR address, ULONG_PTR *value)
{
  SIZE_T done = 0;

  return ReadProcessMemory (GetCurrentProcess (), (LPCVOID) address,
                            value, sizeof (*value), &done) &&
         done == sizeof (*value);
}


static void
log_stack (const CONTEXT *start)
{
#if defined (__x86_64__) || defined (_M_X64)
  CONTEXT context = *start;
  MEMORY_BASIC_INFORMATION stack;
  ULONG_PTR stack_low = 0;
  ULONG_PTR stack_high = 0;
  char where[DESCRIPTION_SIZE];
  char line[DESCRIPTION_SIZE + 16];

  /* The thread's stack: from its reserved end to the top of the part in
   * use, where the stack pointer is. The report may be written by another
   * thread. */
  if (VirtualQuery ((LPCVOID) (ULONG_PTR) start->Rsp, &stack, sizeof (stack)) == sizeof (stack)) {
    stack_low = (ULONG_PTR) stack.AllocationBase;
    stack_high = (ULONG_PTR) stack.BaseAddress + stack.RegionSize;
  }

  report_line ("Stack:");

  for (int depth = 0; depth < MAX_FRAMES; depth++) {
    /* past the call, which may have been the last instruction of the
     * function: look up the one before a return address */
    DWORD64 pc = depth > 0 ? context.Rip - 1 : context.Rip;
    DWORD64 image_base = 0;
    PRUNTIME_FUNCTION function;

    if (depth > 0 && context.Rip == 0) {
      break;
    }

    describe_address ((const void *) pc, where, sizeof (where));
    snprintf (line, sizeof (line), "  %2d  %s", depth, where);
    report_line (line);

    /* gone off the stack: nothing more to follow */
    if (context.Rsp < stack_low || context.Rsp >= stack_high) {
      break;
    }

    function = RtlLookupFunctionEntry (pc, &image_base, NULL);
    if (function != NULL) {
      PVOID handler_data = NULL;
      DWORD64 establisher = 0;

      RtlVirtualUnwind (UNW_FLAG_NHANDLER, image_base, context.Rip, function,
                        &context, &handler_data, &establisher, NULL);
    } else {
      /* a leaf function, or a call to nowhere: the return address is on top */
      ULONG_PTR return_address;

      if (!read_pointer (context.Rsp, &return_address)) {
        break;
      }
      context.Rip = return_address;
      context.Rsp += sizeof (ULONG_PTR);
    }
  }
#else
  report_line ("(no stack on this processor)");
#endif
}


/* DLLs from neither Dia nor Windows: a virus scanner, a shell extension
 * or an old GTK found on the PATH */
static void
log_foreign_modules (void)
{
  wchar_t windows[MAX_PATH];
  wchar_t dia[MAX_PATH];
  HANDLE snapshot;
  MODULEENTRY32W entry;
  char line[MAX_PATH * 3 + 32];
  char path[MAX_PATH * 3];
  int count = 0;

  if (GetWindowsDirectoryW (windows, MAX_PATH - 1) == 0) {
    windows[0] = 0;
  } else {
    wcscat (windows, L"\\");
  }
  get_dia_folder (dia, MAX_PATH - 1);
  if (dia[0] != 0) {
    wcscat (dia, L"\\");
  }

  snapshot = CreateToolhelp32Snapshot (TH32CS_SNAPMODULE, 0);
  if (snapshot == INVALID_HANDLE_VALUE) {
    return;
  }

  entry.dwSize = sizeof (entry);
  if (Module32FirstW (snapshot, &entry)) {
    do {
      if (!has_prefix (entry.szExePath, windows) &&
          !has_prefix (entry.szExePath, dia)) {
        if (count++ == 0) {
          report_line ("Loaded from elsewhere:");
        }
        path_for_log (entry.szExePath, path, sizeof (path));
        snprintf (line, sizeof (line), "  %s", path);
        report_line (line);
      }
    } while (Module32NextW (snapshot, &entry));
  }

  CloseHandle (snapshot);
}


/* ---------------------------------------------------------------- */
/* The end                                                          */
/* ---------------------------------------------------------------- */

/* A thread for the report: one whose stack overflowed has no room left for
 * anything. */
typedef struct {
  LPTHREAD_START_ROUTINE  func;
  LPVOID                  data;
  HANDLE                  started;
} NewThread;


static DWORD WINAPI
new_thread_main (LPVOID data)
{
  NewThread *thread = data;

  SetEvent (thread->started);

  return thread->func (thread->data);
}


/* Runs @func on a new thread and waits for it. FALSE if that did not
 * start: no thread does while the one that crashed holds the lock for
 * loading DLLs. @thread outlives the call, in case it starts late. */
static gboolean
run_on_new_thread (NewThread              *thread,
                   LPTHREAD_START_ROUTINE  func,
                   LPVOID                  data)
{
  HANDLE handle;
  gboolean ran = FALSE;

  thread->func = func;
  thread->data = data;
  thread->started = CreateEventW (NULL, TRUE, FALSE, NULL);
  if (thread->started == NULL) {
    return FALSE;
  }

  handle = CreateThread (NULL, 256 * 1024, new_thread_main, thread,
                         STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
  if (handle != NULL) {
    if (WaitForSingleObject (thread->started, 5000) == WAIT_OBJECT_0) {
      WaitForSingleObject (handle, INFINITE);
      ran = TRUE;
    }
    CloseHandle (handle);
  }

  return ran;
}


/* The message comes from a dia.exe of its own. A message box on the thread
 * that crashed would have it go on painting Dia's windows meanwhile; one on
 * a new thread never showed in the tests: making the first window of a
 * thread can wait for the thread that crashed. */
static gboolean
start_message_process (const wchar_t *text)
{
  STARTUPINFOW startup = { .cb = sizeof (STARTUPINFOW) };
  PROCESS_INFORMATION process;
  wchar_t exe[MAX_PATH];
  wchar_t command[MAX_PATH + 32];
  DWORD n = GetModuleFileNameW (NULL, exe, MAX_PATH);

  if (n == 0 || n >= MAX_PATH ||
      !SetEnvironmentVariableW (STOP_MESSAGE_VARIABLE, text)) {
    return FALSE;
  }

  wcscpy (command, L"\"");
  wcscat (command, exe);
  wcscat (command, L"\" " STOP_MESSAGE_ARGUMENT);

  if (!CreateProcessW (exe, command, NULL, NULL, FALSE, 0, NULL, NULL,
                       &startup, &process)) {
    return FALSE;
  }

  /* in front, even if Dia was not */
  AllowSetForegroundWindow (process.dwProcessId);
  CloseHandle (process.hThread);
  CloseHandle (process.hProcess);

  return TRUE;
}


/* The dia.exe that shows the message, see start_message_process (). With
 * GTK, as Dia: the text can be copied. */
static void
show_message_and_exit (void)
{
  DWORD size = GetEnvironmentVariableW (STOP_MESSAGE_VARIABLE, NULL, 0);
  wchar_t *wide = size > 0 ? malloc (size * sizeof (wchar_t)) : NULL;
  char *text = NULL;

  if (wide != NULL && GetEnvironmentVariableW (STOP_MESSAGE_VARIABLE, wide, size) > 0) {
    text = g_utf16_to_utf8 (wide, -1, NULL, NULL, NULL);
  }

  if (text != NULL && gtk_init_check (NULL, NULL)) {
    GtkWidget *dialog = gtk_message_dialog_new (NULL, 0, GTK_MESSAGE_ERROR,
                                                GTK_BUTTONS_CLOSE, "%s", text);
    GtkWidget *area = gtk_message_dialog_get_message_area (GTK_MESSAGE_DIALOG (dialog));
    GList *children = gtk_container_get_children (GTK_CONTAINER (area));

    for (GList *l = children; l != NULL; l = l->next) {
      if (GTK_IS_LABEL (l->data)) {
        gtk_label_set_selectable (GTK_LABEL (l->data), TRUE);
      }
    }
    g_list_free (children);

    gtk_window_set_title (GTK_WINDOW (dialog), "Dia Remastered");
    gtk_window_set_position (GTK_WINDOW (dialog), GTK_WIN_POS_CENTER);
    gtk_window_set_keep_above (GTK_WINDOW (dialog), TRUE);
    /* not all of the text selected */
    gtk_widget_grab_focus (gtk_dialog_get_widget_for_response (GTK_DIALOG (dialog),
                                                               GTK_RESPONSE_CLOSE));
    gtk_dialog_run (GTK_DIALOG (dialog));
  } else if (wide != NULL) {
    /* sharp on a screen at 125 % or more */
    SetProcessDPIAware ();
    MessageBoxW (NULL, wide, L"Dia Remastered",
                 MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
  }

  ExitProcess (0);
}


/* Tell the user, and where the log is */
static void
show_stop_message (const char *what)
{
  wchar_t log_path[MAX_PATH * 2] = L"";
  const wchar_t *shown = log_path;
  char *path = NULL;
  char *text;
  wchar_t *wide;

  /* exports from a script: no one there to click OK */
  if (!app_is_interactive ()) {
    return;
  }

  if (log_file != INVALID_HANDLE_VALUE) {
    DWORD n = GetFinalPathNameByHandleW (log_file, log_path, G_N_ELEMENTS (log_path),
                                         FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);

    if (n == 0 || n >= G_N_ELEMENTS (log_path)) {
      log_path[0] = 0;
    } else if (wcsncmp (log_path, L"\\\\?\\", 4) == 0) {
      shown = log_path + 4;
    }
    path = g_utf16_to_utf8 (shown, -1, NULL, NULL, NULL);
  }

  if (path != NULL && path[0] != 0) {
    text = g_strdup_printf (_("Dia Remastered has to stop because of an error:\n"
                              "%s\n\n"
                              "The details are in this file:\n%s\n\n"
                              "Please send it along with a few words on what you "
                              "were doing, so that the error can be fixed."),
                            what, path);
  } else {
    text = g_strdup_printf (_("Dia Remastered has to stop because of an error:\n"
                              "%s"),
                            what);
  }

  wide = g_utf8_to_utf16 (text, -1, NULL, NULL, NULL);
  if (!start_message_process (wide ? wide :
                              L"Dia Remastered has to stop because of an error.")) {
    log_line ("The message could not be shown");
  }

  g_free (wide);

  g_free (text);
  g_free (path);
}


static void
stop_report (const char *what, const CONTEXT *context)
{
  CONTEXT here;
  DWORD me = GetCurrentThreadId ();

  if (InterlockedExchange (&stopping, 1) != 0) {
    /* Another thread writes the report, the program ends with it. A crash
     * while writing it ends the program now. */
    if (me != reporter) {
      Sleep (INFINITE);
    }
    return;
  }
  reporter = me;

  report_line ("");
  report_line ("Dia Remastered stopped:");
  report_line (what);

  if (context == NULL) {
    RtlCaptureContext (&here);
    context = &here;
  }
  log_stack (context);
  log_foreign_modules ();
  report_line ("");

  if (log_file != INVALID_HANDLE_VALUE) {
    FlushFileBuffers (log_file);
  }

  show_stop_message (what);
}


static const char *
exception_name (DWORD code)
{
  switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:
      return "access violation";
    case EXCEPTION_STACK_OVERFLOW:
      return "stack overflow";
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
      return "division by zero";
    case EXCEPTION_ILLEGAL_INSTRUCTION:
      return "illegal instruction";
    case EXCEPTION_PRIV_INSTRUCTION:
      return "privileged instruction";
    case EXCEPTION_IN_PAGE_ERROR:
      return "in page error";
    case EXCEPTION_BREAKPOINT:
      return "breakpoint";
    case EXCEPTION_DATATYPE_MISALIGNMENT:
      return "misaligned data";
    case 0xC0000374:
      return "heap corruption";
    case 0xC0000409:
      return "stack buffer overrun";
    case 0xE06D7363:
      return "C++ exception";
    default:
      return "exception";
  }
}


/* Not inlined: exception_filter () has to make do with what is left of a
 * stack that overflowed */
G_NO_INLINE static void
report_exception (EXCEPTION_POINTERS *info)
{
  const EXCEPTION_RECORD *record = info->ExceptionRecord;
  char where[DESCRIPTION_SIZE];
  char what[DESCRIPTION_SIZE + 128];

  describe_address (record->ExceptionAddress, where, sizeof (where));
  snprintf (what, sizeof (what), "%s (0x%08lx) in %s",
            exception_name (record->ExceptionCode),
            (unsigned long) record->ExceptionCode, where);

  if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION &&
      record->NumberParameters >= 2) {
    size_t len = strlen (what);
    ULONG_PTR kind = record->ExceptionInformation[0];

    snprintf (what + len, sizeof (what) - len, ", %s %p",
              kind == 1 ? "writing" : (kind == 8 ? "executing" : "reading"),
              (void *) record->ExceptionInformation[1]);
  }

  stop_report (what, info->ContextRecord);
}


static DWORD WINAPI
report_exception_thread (LPVOID info)
{
  report_exception (info);

  return 0;
}


static LONG WINAPI
exception_filter (EXCEPTION_POINTERS *info)
{
  static NewThread thread;

  /* no room is left on a stack that overflowed */
  if (info->ExceptionRecord->ExceptionCode != EXCEPTION_STACK_OVERFLOW ||
      !run_on_new_thread (&thread, report_exception_thread, info)) {
    report_exception (info);
  }

  /* ends the program */
  return EXCEPTION_EXECUTE_HANDLER;
}


static void
abort_handler (int signal_number)
{
  stop_report ("abort ()", NULL);
  /* the C runtime ends the program when this returns */
}


#ifdef _UCRT
static void
invalid_parameter (const wchar_t *expression,
                   const wchar_t *function,
                   const wchar_t *file,
                   unsigned int   line,
                   uintptr_t      reserved)
{
  static volatile LONG count = 0;
  CONTEXT here;

  /* The C runtime goes on and returns an error to the caller, it used to
   * end the program without a word */
  if (InterlockedIncrement (&count) <= 5) {
    report_line ("The C runtime was given an invalid parameter");
    RtlCaptureContext (&here);
    log_stack (&here);
  }
}
#endif


/* A crash while Windows calls into Dia (painting, a window message) used
 * to be swallowed on 64 bit Windows: the program went on in a broken state
 * or vanished. Have it reach exception_filter (). */
static void
report_callback_exceptions (void)
{
  typedef BOOL (WINAPI *GetPolicyFunc) (LPDWORD);
  typedef BOOL (WINAPI *SetPolicyFunc) (DWORD);
  HMODULE kernel = GetModuleHandleW (L"kernel32.dll");
  GetPolicyFunc get_policy;
  SetPolicyFunc set_policy;
  DWORD flags = 0;

  if (kernel == NULL) {
    return;
  }

  get_policy = (GetPolicyFunc) (void (*) (void))
                 GetProcAddress (kernel, "GetProcessUserModeExceptionPolicy");
  set_policy = (SetPolicyFunc) (void (*) (void))
                 GetProcAddress (kernel, "SetProcessUserModeExceptionPolicy");
  if (get_policy != NULL && set_policy != NULL && get_policy (&flags)) {
    /* PROCESS_CALLBACK_FILTER_ENABLED */
    set_policy (flags & ~0x1);
  }
}


/* ---------------------------------------------------------------- */
/* Messages                                                         */
/* ---------------------------------------------------------------- */

static GLogWriterOutput
log_writer (GLogLevelFlags   log_level,
            const GLogField *fields,
            gsize            n_fields,
            gpointer         user_data)
{
  const char *domain = NULL;
  gboolean fatal = (log_level & (G_LOG_FLAG_FATAL | G_LOG_LEVEL_ERROR)) != 0;
  char *text;
  char *for_log;

  for (gsize i = 0; i < n_fields; i++) {
    if (g_strcmp0 (fields[i].key, "GLIB_DOMAIN") == 0) {
      domain = fields[i].value;
    }
  }

  /* debug and info only when G_MESSAGES_DEBUG asks for them */
  if (!fatal && g_log_writer_default_would_drop (log_level, domain)) {
    return G_LOG_WRITER_HANDLED;
  }

  text = g_log_writer_format_fields (log_level, fields, n_fields, FALSE);
  g_strchug (text);
  for_log = hide_profile (text);
  log_line (for_log);
  console_line (text);

  if (fatal) {
    /* GLib ends the program after this one */
    stop_report (for_log, NULL);
  }

  g_free (for_log);
  g_free (text);

  return G_LOG_WRITER_HANDLED;
}


static void
print_handler (const char *text)
{
  write_to (out_handle, text);
}


static void
printerr_handler (const char *text)
{
  char *for_log = hide_profile (text);

  log_text (for_log);
  write_to (err_handle, text);
  g_free (for_log);
}


/* Settings from other programs that change what GLib, GTK or Dia do */
static void
log_environment (void)
{
  static const wchar_t *const prefixes[] = {
    L"DIA_", L"GTK", L"GDK", L"G_", L"GIO", L"GSETTINGS", L"PANGO", L"XDG_",
    L"FONTCONFIG", L"FC_", L"CAIRO", L"HOME=", L"LANG=", L"LANGUAGE=",
    L"LC_ALL=", L"LC_MESSAGES="
  };
  wchar_t *block = GetEnvironmentStringsW ();
  char line[2048];
  char value[2000];

  if (block == NULL) {
    return;
  }

  for (const wchar_t *var = block; *var; var += wcslen (var) + 1) {
    for (gsize i = 0; i < G_N_ELEMENTS (prefixes); i++) {
      if (has_prefix (var, prefixes[i])) {
        path_for_log (var, value, sizeof (value));
        snprintf (line, sizeof (line), "Environment: %s", value);
        log_line (line);
        break;
      }
    }
  }

  FreeEnvironmentStringsW (block);
}


/* a folder on a local disk: a network folder, or one on a drive that has to
 * spin up, can keep a look at it waiting for many seconds */
static gboolean
is_local_folder (const wchar_t *dir)
{
  wchar_t root[] = L"C:\\";

  if (dir[0] == 0 || dir[1] != L':') {
    return FALSE;
  }

  root[0] = dir[0];

  return GetDriveTypeW (root) == DRIVE_FIXED;
}


/* GTK or GLib DLLs of other programs on the PATH */
static void
log_path_dlls (void)
{
  static const wchar_t *const dlls[] = {
    L"libglib-2.0-0.dll", L"libgtk-3-0.dll", L"libgtk-win32-2.0-0.dll",
    L"libcairo-2.dll", L"libxml2-2.dll", L"libxml2.dll"
  };
  DWORD size = GetEnvironmentVariableW (L"PATH", NULL, 0);
  wchar_t *path;
  wchar_t dia_bin[MAX_PATH];

  if (size == 0) {
    return;
  }

  get_dia_folder (dia_bin, MAX_PATH);
  wcsncat (dia_bin, L"\\bin", MAX_PATH - wcslen (dia_bin) - 1);

  path = malloc (size * sizeof (wchar_t));
  if (path == NULL || GetEnvironmentVariableW (L"PATH", path, size) == 0) {
    free (path);
    return;
  }

  for (wchar_t *dir = path; dir != NULL && *dir != 0; ) {
    wchar_t *next = wcschr (dir, L';');

    if (next != NULL) {
      *next++ = 0;
    }

    if (is_local_folder (dir) && _wcsicmp (dir, dia_bin) != 0 && wcslen (dir) < MAX_PATH) {
      for (gsize i = 0; i < G_N_ELEMENTS (dlls); i++) {
        wchar_t file[MAX_PATH * 2];
        char shown[MAX_PATH * 6];
        char line[MAX_PATH * 6 + 64];

        wcscpy (file, dir);
        wcscat (file, L"\\");
        wcscat (file, dlls[i]);
        if (GetFileAttributesW (file) != INVALID_FILE_ATTRIBUTES) {
          path_for_log (file, shown, sizeof (shown));
          snprintf (line, sizeof (line), "On the PATH: %s", shown);
          log_line (line);
        }
      }
    }
    dir = next;
  }

  free (path);
}


static void
log_open (void)
{
  char *log_path = g_build_filename (g_get_tmp_dir (), LOG_NAME, NULL);
  char *previous_path = g_build_filename (g_get_tmp_dir (), LOG_PREVIOUS_NAME, NULL);
  wchar_t *log_wide = g_utf8_to_utf16 (log_path, -1, NULL, NULL, NULL);
  wchar_t *previous_wide = g_utf8_to_utf16 (previous_path, -1, NULL, NULL, NULL);

  if (log_wide != NULL && previous_wide != NULL) {
    /* keep the log of the run before, it may tell why that one ended */
    MoveFileExW (log_wide, previous_wide, MOVEFILE_REPLACE_EXISTING);
    log_file = CreateFileW (log_wide, GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_DELETE, NULL,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
  }

  /* held open by something else: one log for each Dia then */
  for (int i = 2; log_file == INVALID_HANDLE_VALUE && i < 10; i++) {
    char *name = g_strdup_printf ("dia-remastered-%d.log", i);
    char *path = g_build_filename (g_get_tmp_dir (), name, NULL);
    wchar_t *wide = g_utf8_to_utf16 (path, -1, NULL, NULL, NULL);

    if (wide != NULL) {
      log_file = CreateFileW (wide, GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_DELETE, NULL,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    }
    g_free (wide);
    g_free (path);
    g_free (name);
  }

  g_free (previous_wide);
  g_free (log_wide);
  g_free (previous_path);
  g_free (log_path);
}


static void
log_start (int argc)
{
  typedef LONG (WINAPI *GetVersionFunc) (OSVERSIONINFOW *);
  OSVERSIONINFOW version = { .dwOSVersionInfoSize = sizeof (OSVERSIONINFOW) };
  GetVersionFunc get_version;
  SYSTEMTIME now;
  wchar_t exe[MAX_PATH];
  char exe_shown[MAX_PATH * 3];
  char *locale = g_win32_getlocale ();
  char line[1024];

  /* GetVersionEx () says Windows 8 to programs without a manifest */
  get_version = (GetVersionFunc) (void (*) (void))
                  GetProcAddress (GetModuleHandleW (L"ntdll.dll"), "RtlGetVersion");
  if (get_version == NULL || get_version (&version) != 0) {
    version.dwMajorVersion = version.dwMinorVersion = version.dwBuildNumber = 0;
  }

  if (GetModuleFileNameW (NULL, exe, MAX_PATH) == 0) {
    exe[0] = 0;
  }
  path_for_log (exe, exe_shown, sizeof (exe_shown));

  GetLocalTime (&now);
  snprintf (line, sizeof (line),
            "Dia Remastered %s started %04d-%02d-%02d %02d:%02d:%02d with %d argument(s)",
            dia_version_string (), now.wYear, now.wMonth, now.wDay,
            now.wHour, now.wMinute, now.wSecond, argc > 0 ? argc - 1 : 0);
  log_line (line);
  snprintf (line, sizeof (line),
            "Windows %lu.%lu.%lu, %s, GTK %u.%u.%u, GLib %u.%u.%u, %s",
            (unsigned long) version.dwMajorVersion,
            (unsigned long) version.dwMinorVersion,
            (unsigned long) version.dwBuildNumber,
            locale ? locale : "?",
            gtk_get_major_version (), gtk_get_minor_version (),
            gtk_get_micro_version (),
            glib_major_version, glib_minor_version, glib_micro_version,
            exe_shown);
  log_line (line);

  g_free (locale);
}


/* exit (): the end, but too early before the window showed */
static void
log_exit (void)
{
  CONTEXT here;

  if (stopping) {
    return;
  }

  if (!ui_started && app_is_interactive ()) {
    report_line ("");
    report_line ("Dia Remastered ended before its window showed, exit () was called:");
    RtlCaptureContext (&here);
    log_stack (&here);
    log_foreign_modules ();
  } else {
    log_line ("Dia Remastered ended");
  }

  if (log_file != INVALID_HANDLE_VALUE) {
    FlushFileBuffers (log_file);
  }
}


/**
 * dia_win32_startup:
 * @argc: the number of arguments
 * @argv: the arguments
 *
 * Call first thing in main(): sets up the console, the log and the crash
 * report.
 */
void
dia_win32_startup (int argc, char **argv)
{
  HANDLE std_out = GetStdHandle (STD_OUTPUT_HANDLE);
  HANDLE std_err = GetStdHandle (STD_ERROR_HANDLE);

  /* only there to show the message of a Dia that has to stop */
  if (argc == 2 && strcmp (argv[1], STOP_MESSAGE_ARGUMENT) == 0) {
    show_message_and_exit ();
  }

  if (handle_usable (std_out)) {
    out_handle = std_out;
  }
  if (handle_usable (std_err)) {
    err_handle = std_err;
  }

  /* Typed into a console: a windows program gets none of its own, so
   * --help, --version and exports reported nothing. Use the one it was
   * started from until the user interface is up. */
  if (out_handle == NULL && err_handle == NULL &&
      AttachConsole (ATTACH_PARENT_PROCESS)) {
    HANDLE console = CreateFileW (L"CONOUT$", GENERIC_READ | GENERIC_WRITE,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                  OPEN_EXISTING, 0, NULL);

    if (console != INVALID_HANDLE_VALUE) {
      out_handle = err_handle = console;
      own_console = TRUE;
      /* for code that writes with printf () */
      freopen ("CONOUT$", "w", stdout);
      freopen ("CONOUT$", "w", stderr);
      /* Ctrl+C there is meant for the shell, not for Dia */
      SetConsoleCtrlHandler (NULL, TRUE);
    } else {
      FreeConsole ();
    }
  }

  profile_utf8 = g_strdup (g_getenv ("USERPROFILE"));

  log_open ();
  log_start (argc);
  log_environment ();
  log_path_dlls ();

  g_log_set_writer_func (log_writer, NULL, NULL);
  g_set_print_handler (print_handler);
  g_set_printerr_handler (printerr_handler);

  for (int i = 1; i < argc; i++) {
    if (g_strcmp0 (argv[i], "--verbose") == 0) {
      verbose = TRUE;
    }
  }

  /* Started from the Explorer or a shortcut: should Dia end before its
   * window shows, the log tells how far it got */
  if (out_handle == NULL && err_handle == NULL) {
    trace_start = TRUE;
    dia_log_message_enable (TRUE);
  }

  atexit (log_exit);
  report_callback_exceptions ();
  SetUnhandledExceptionFilter (exception_filter);
#ifdef _UCRT
  /* abort () ends in our handler, not in a silent fast fail */
  _set_abort_behavior (0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
  signal (SIGABRT, abort_handler);
#ifdef _UCRT
  _set_invalid_parameter_handler (invalid_parameter);
#endif
}


/* ---------------------------------------------------------------- */
/* DIA_CRASH_TEST: so that the tests see the report work            */
/* ---------------------------------------------------------------- */

static int volatile *volatile nowhere = NULL;


G_NO_INLINE static void
crash_test_access (void)
{
  *nowhere = 1;
}


G_NO_INLINE static int
crash_test_overflow (volatile char *previous, int depth)
{
  volatile char here[512];

  here[0] = previous ? previous[0] : 1;
  if (depth == G_MAXINT) {
    return here[0];
  }

  return crash_test_overflow (here, depth + 1) + here[1];
}


static gboolean
crash_test (gpointer data)
{
  const char *what = data;

  if (g_strcmp0 (what, "access") == 0) {
    crash_test_access ();
  } else if (g_strcmp0 (what, "overflow") == 0) {
    crash_test_overflow (NULL, 0);
  } else if (g_strcmp0 (what, "abort") == 0) {
    abort ();
  } else if (g_strcmp0 (what, "error") == 0) {
    g_error ("DIA_CRASH_TEST=error");
  } else {
    g_critical ("DIA_CRASH_TEST=%s, no such test", what);
  }

  return G_SOURCE_REMOVE;
}


/* the screens: their size and scale tell about drawing problems */
static void
log_screens (void)
{
  GdkDisplay *display = gdk_display_get_default ();
  int n = display != NULL ? gdk_display_get_n_monitors (display) : 0;

  for (int i = 0; i < n; i++) {
    GdkMonitor *monitor = gdk_display_get_monitor (display, i);
    GdkRectangle area;
    char line[256];

    if (monitor == NULL) {
      continue;
    }

    gdk_monitor_get_geometry (monitor, &area);
    snprintf (line, sizeof (line), "Screen %d: %dx%d at %d,%d, scale %d%s",
              i + 1, area.width, area.height, area.x, area.y,
              gdk_monitor_get_scale_factor (monitor),
              gdk_monitor_is_primary (monitor) ? ", primary" : "");
    log_line (line);
  }
}


/**
 * dia_win32_ui_started:
 *
 * The user interface is up: let go of the console, closing it must not
 * close Dia. Messages only go to the log from now on.
 */
void
dia_win32_ui_started (void)
{
  const char *test = g_getenv ("DIA_CRASH_TEST");

  log_line ("User interface started");
  ui_started = TRUE;
  log_screens ();

  if (trace_start && !verbose) {
    dia_log_message_enable (FALSE);
  }

  if (test != NULL) {
    /* from the main loop, as a crash in Dia would be */
    g_timeout_add_seconds (3, crash_test, g_strdup (test));
  }

  if (!own_console) {
    return;
  }

  FreeConsole ();
  CloseHandle (out_handle);
  out_handle = err_handle = NULL;
  own_console = FALSE;
  freopen ("NUL", "w", stdout);
  freopen ("NUL", "w", stderr);
}

/* Dia Remastered -- fallback for the xpm-pixbuf helper library
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * A small, self contained parser for XPM data compiled into the program.
 * It supports everything Dia's built-in icons use: an arbitrary number of
 * characters per pixel, "None" (transparent), #RGB / #RRGGBB / #RRRRGGGGBBBB
 * colours, and the colour names the icons use.  For anything else it
 * asks gdk-pixbuf (which knows the full X11 colour table).
 */

#include "config.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "xpm-pixbuf.h"


typedef struct {
  const char *name;
  guint32     rgb;
} XpmNamedColour;

/* The colour names that appear in Dia's XPM files, plus a few common ones */
static const XpmNamedColour named_colours[] = {
  { "black",       0x000000 },
  { "white",       0xffffff },
  { "red",         0xff0000 },
  { "green",       0x00ff00 },
  { "blue",        0x0000ff },
  { "yellow",      0xffff00 },
  { "cyan",        0x00ffff },
  { "magenta",     0xff00ff },
  { "gray",        0xbebebe },
  { "grey",        0xbebebe },
  { "darkgray",    0xa9a9a9 },
  { "darkgrey",    0xa9a9a9 },
  { "lightgray",   0xd3d3d3 },
  { "lightgrey",   0xd3d3d3 },
  { "gray50",      0x7f7f7f },
  { "grey50",      0x7f7f7f },
  { "orange",      0xffa500 },
  { "brown",       0xa52a2a },
  { "navy",        0x000080 },
  { "darkblue",    0x00008b },
  { "darkgreen",   0x006400 },
  { "darkred",     0x8b0000 },
};


static gboolean
parse_hex_colour (const char *spec, guint32 *rgb)
{
  size_t len = strlen (spec);
  size_t per;
  guint32 comp[3];

  if (len == 0 || len % 3 != 0 || len > 12) {
    return FALSE;
  }

  per = len / 3;
  for (int i = 0; i < 3; i++) {
    char buf[5] = { 0, };
    char *end = NULL;
    unsigned long v;

    memcpy (buf, spec + i * per, per);
    v = strtoul (buf, &end, 16);
    if (end == NULL || *end != '\0') {
      return FALSE;
    }
    /* scale the component to 8 bits */
    switch (per) {
      case 1: comp[i] = v * 17; break;
      case 2: comp[i] = v; break;
      case 3: comp[i] = v >> 4; break;
      case 4: comp[i] = v >> 8; break;
      default: return FALSE;
    }
  }

  *rgb = (comp[0] << 16) | (comp[1] << 8) | comp[2];
  return TRUE;
}


/* returns FALSE if transparent, TRUE if opaque and @rgb set */
static gboolean
parse_colour (const char *spec, guint32 *rgb, gboolean *ok)
{
  *ok = TRUE;

  if (g_ascii_strcasecmp (spec, "none") == 0) {
    return FALSE;
  }

  if (spec[0] == '#') {
    if (parse_hex_colour (spec + 1, rgb)) {
      return TRUE;
    }
    *ok = FALSE;
    return TRUE;
  }

  for (gsize i = 0; i < G_N_ELEMENTS (named_colours); i++) {
    if (g_ascii_strcasecmp (spec, named_colours[i].name) == 0) {
      *rgb = named_colours[i].rgb;
      return TRUE;
    }
  }

  *ok = FALSE;
  return TRUE;
}


/* Extract the colour for visual "c" (falling back to "m", "g4", "g", "s")
 * from a colour line like "a c #FF0000" or "b s none c None" */
static char *
extract_colour_spec (const char *rest)
{
  static const char *const order[] = { "c", "g", "g4", "m" };
  char **tokens = g_strsplit_set (rest, " \t", -1);
  char *found[G_N_ELEMENTS (order)] = { NULL, };
  char *result = NULL;
  int n = 0;
  char *cleaned[64];

  /* drop empty tokens */
  for (int i = 0; tokens[i] != NULL && n < 63; i++) {
    if (tokens[i][0] != '\0') {
      cleaned[n++] = tokens[i];
    }
  }
  cleaned[n] = NULL;

  for (int i = 0; i < n - 1; i++) {
    for (gsize k = 0; k < G_N_ELEMENTS (order); k++) {
      if (strcmp (cleaned[i], order[k]) == 0 && found[k] == NULL) {
        /* colour names may contain spaces ("light grey"): join until
         * the next key */
        GString *val = g_string_new (cleaned[i + 1]);
        int j = i + 2;
        while (j < n &&
               strcmp (cleaned[j], "c") != 0 && strcmp (cleaned[j], "m") != 0 &&
               strcmp (cleaned[j], "g") != 0 && strcmp (cleaned[j], "g4") != 0 &&
               strcmp (cleaned[j], "s") != 0) {
          g_string_append (val, cleaned[j]);
          j++;
        }
        found[k] = g_string_free (val, FALSE);
      }
    }
  }

  for (gsize k = 0; k < G_N_ELEMENTS (order); k++) {
    if (result == NULL && found[k] != NULL) {
      result = found[k];
    } else {
      g_free (found[k]);
    }
  }

  g_strfreev (tokens);
  return result;
}


static GdkPixbuf *
load_with_gdk_pixbuf (const char **data)
{
  GdkPixbuf *pixbuf;

  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  pixbuf = gdk_pixbuf_new_from_xpm_data (data);
  G_GNUC_END_IGNORE_DEPRECATIONS

  return pixbuf;
}


GdkPixbuf *
xpm_pixbuf_load (const char **data)
{
  int width, height, n_colours, cpp;
  GHashTable *colours;
  GdkPixbuf *pixbuf;
  guchar *pixels;
  int rowstride;
  gboolean fallback = FALSE;

  g_return_val_if_fail (data != NULL && data[0] != NULL, NULL);

  if (sscanf (data[0], "%d %d %d %d", &width, &height, &n_colours, &cpp) != 4 ||
      width <= 0 || height <= 0 || n_colours <= 0 || cpp <= 0 || cpp > 8) {
    g_warning ("Invalid XPM header '%s'", data[0]);
    return NULL;
  }

  colours = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, g_free);

  for (int i = 0; i < n_colours; i++) {
    const char *line = data[1 + i];
    char *key, *spec;
    guint32 rgb = 0;
    gboolean ok;
    guint32 *value;

    if (line == NULL || (int) strlen (line) < cpp) {
      g_hash_table_unref (colours);
      g_warning ("Truncated XPM colour table");
      return NULL;
    }

    key = g_strndup (line, cpp);
    spec = extract_colour_spec (line + cpp);
    if (spec == NULL) {
      g_free (key);
      fallback = TRUE;
      break;
    }

    value = g_new (guint32, 1);
    if (parse_colour (spec, &rgb, &ok)) {
      *value = 0xff000000 | rgb;
    } else {
      *value = 0;
    }
    g_free (spec);

    if (!ok) {
      g_free (key);
      g_free (value);
      fallback = TRUE;
      break;
    }

    g_hash_table_insert (colours, key, value);
  }

  if (fallback) {
    g_hash_table_unref (colours);
    return load_with_gdk_pixbuf (data);
  }

  pixbuf = gdk_pixbuf_new (GDK_COLORSPACE_RGB, TRUE, 8, width, height);
  pixels = gdk_pixbuf_get_pixels (pixbuf);
  rowstride = gdk_pixbuf_get_rowstride (pixbuf);

  for (int y = 0; y < height; y++) {
    const char *row = data[1 + n_colours + y];
    guchar *p = pixels + y * rowstride;
    char key[9];

    if (row == NULL || (int) strlen (row) < width * cpp) {
      g_warning ("Truncated XPM pixel data");
      g_hash_table_unref (colours);
      g_object_unref (pixbuf);
      return NULL;
    }

    for (int x = 0; x < width; x++) {
      guint32 *value;

      memcpy (key, row + x * cpp, cpp);
      key[cpp] = '\0';
      value = g_hash_table_lookup (colours, key);
      if (value) {
        p[0] = (*value >> 16) & 0xff;
        p[1] = (*value >> 8) & 0xff;
        p[2] = *value & 0xff;
        p[3] = (*value >> 24) & 0xff;
      } else {
        p[0] = p[1] = p[2] = p[3] = 0;
      }
      p += 4;
    }
  }

  g_hash_table_unref (colours);

  return pixbuf;
}

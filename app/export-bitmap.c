/* Dia -- a diagram creation/manipulation program
 * Copyright (C) 1998 Alexander Larsson
 *
 * export-bitmap.c: image size for the bitmap (PNG, JPEG, ...) export
 *
 * Dia 0.97 asked for the size of an exported PNG. The current bitmap
 * exporters always use 20 pixel per cm, which makes network plans and
 * the like blurry in documents. This brings the question back, for every
 * bitmap format, and also makes --size work again on the command line.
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

#include "config.h"

#include <glib/gi18n-lib.h>

#include <math.h>

#include "export-bitmap.h"
#include "persistence.h"

/* The bitmap exporters (plug-ins/cairo, plug-ins/pixbuf) render with
 * 20 pixel per cm times the page scaling and add one pixel of padding */
#define BITMAP_PX_PER_CM  20.0
#define BITMAP_MAX_SIDE   16384
#define BITMAP_MAX_PIXELS 128e6 /* 512 MiB with 4 bytes per pixel */
#define BITMAP_MIN_SCALE  0.01
#define CM_PER_INCH       2.54

#define SCALE_ROLE "export-bitmap-scale"


/**
 * dia_export_filter_is_bitmap:
 * @ef: the #DiaExportFilter
 *
 * Returns: %TRUE if @ef writes a bitmap whose size can be chosen
 */
gboolean
dia_export_filter_is_bitmap (DiaExportFilter *ef)
{
  if (ef == NULL || ef->unique_name == NULL) {
    return FALSE;
  }

  return g_strcmp0 (ef->unique_name, "cairo-png") == 0 ||
         g_strcmp0 (ef->unique_name, "cairo-alpha-png") == 0 ||
         g_str_has_prefix (ef->unique_name, "pixbuf-");
}


/* The size in pixel (without padding) at scale 1.0 */
static void
bitmap_base_size (DiagramData *data, double *width, double *height)
{
  double zoom = BITMAP_PX_PER_CM * data->paper.scaling;

  *width = MAX (0.0, data->extents.right - data->extents.left) * zoom;
  *height = MAX (0.0, data->extents.bottom - data->extents.top) * zoom;
}


/* What the exporters make of it */
static int
bitmap_pixels (double base, double scale)
{
  return (int) ceil (base * scale) + 1;
}


static double
bitmap_scale_for_pixels (double base, int pixels)
{
  /* A hair less than exact: base * scale must not end up a rounding
   * error above pixels - 1, ceil() would add a whole pixel */
  return base > 0.0 ? MAX (1, pixels - 1) / base * (1.0 - 1e-9) : 1.0;
}


static double
bitmap_max_scale (double base_w, double base_h)
{
  double longest = MAX (base_w, base_h);
  double scale = longest > 0.0 ? (BITMAP_MAX_SIDE - 1) / longest : 1.0;

  if (base_w > 0.0 && base_h > 0.0) {
    scale = MIN (scale, sqrt (BITMAP_MAX_PIXELS / (base_w * base_h)));
  }

  return MAX (scale, BITMAP_MIN_SCALE);
}


static gboolean
parse_side (const char *str, int *value)
{
  guint64 number;

  if (str[0] == '\0') {
    *value = 0;
    return TRUE;
  }

  if (!g_ascii_string_to_unsigned (str, 10, 1, BITMAP_MAX_SIDE, &number, NULL)) {
    return FALSE;
  }

  *value = (int) number;

  return TRUE;
}


/**
 * dia_export_bitmap_scale_for_size:
 * @data: the diagram to export
 * @size: the wanted size as "WxH", "Wx" or "xH" in pixel
 * @scale: (out): the scale to pass to dia_export_bitmap_with_scale()
 *
 * With both width and height given the image fits into them, the aspect
 * ratio of the diagram is always kept.
 *
 * Returns: %FALSE if @size can't be understood
 */
gboolean
dia_export_bitmap_scale_for_size (DiagramData *data,
                                  const char  *size,
                                  double      *scale)
{
  double base_w, base_h, result = 0.0;
  char **parts;
  int width = 0, height = 0;
  gboolean valid;

  g_return_val_if_fail (data != NULL && scale != NULL, FALSE);

  if (size == NULL) {
    return FALSE;
  }

  parts = g_strsplit_set (size, "xX", -1);
  valid = g_strv_length (parts) == 2 &&
          parse_side (g_strstrip (parts[0]), &width) &&
          parse_side (g_strstrip (parts[1]), &height) &&
          (width > 0 || height > 0);
  g_strfreev (parts);

  if (!valid) {
    return FALSE;
  }

  bitmap_base_size (data, &base_w, &base_h);

  if (width > 0 && base_w > 0.0) {
    result = bitmap_scale_for_pixels (base_w, width);
  }

  if (height > 0 && base_h > 0.0) {
    double from_height = bitmap_scale_for_pixels (base_h, height);

    result = result > 0.0 ? MIN (result, from_height) : from_height;
  }

  *scale = result > 0.0 ? CLAMP (result,
                                 BITMAP_MIN_SCALE,
                                 bitmap_max_scale (base_w, base_h)) : 1.0;

  return TRUE;
}


typedef struct {
  double         base_w;
  double         base_h;
  double         scale;
  double         max_scale;
  GtkSpinButton *width;
  GtkSpinButton *height;
  GtkSpinButton *dpi;
  gboolean       updating;
} BitmapSizeDialog;


static void
bitmap_dialog_sync (BitmapSizeDialog *dlg, GtkSpinButton *source)
{
  dlg->updating = TRUE;

  if (source != dlg->width) {
    gtk_spin_button_set_value (dlg->width,
                               bitmap_pixels (dlg->base_w, dlg->scale));
  }

  if (source != dlg->height) {
    gtk_spin_button_set_value (dlg->height,
                               bitmap_pixels (dlg->base_h, dlg->scale));
  }

  if (source != dlg->dpi) {
    gtk_spin_button_set_value (dlg->dpi,
                               dlg->scale * BITMAP_PX_PER_CM * CM_PER_INCH);
  }

  dlg->updating = FALSE;
}


static void
bitmap_dialog_changed (GtkSpinButton *spin, BitmapSizeDialog *dlg)
{
  double scale;

  if (dlg->updating) {
    return;
  }

  if (spin == dlg->width) {
    scale = bitmap_scale_for_pixels (dlg->base_w,
                                     gtk_spin_button_get_value_as_int (spin));
  } else if (spin == dlg->height) {
    scale = bitmap_scale_for_pixels (dlg->base_h,
                                     gtk_spin_button_get_value_as_int (spin));
  } else {
    scale = gtk_spin_button_get_value (spin) / (BITMAP_PX_PER_CM * CM_PER_INCH);
  }

  dlg->scale = CLAMP (scale, BITMAP_MIN_SCALE, dlg->max_scale);

  bitmap_dialog_sync (dlg, spin);
}


static GtkSpinButton *
bitmap_dialog_add_row (GtkGrid          *grid,
                       int               row,
                       const char       *label_text,
                       const char       *unit_text,
                       double            max,
                       int               digits,
                       BitmapSizeDialog *dlg)
{
  GtkWidget *label = gtk_label_new_with_mnemonic (label_text);
  GtkWidget *unit = gtk_label_new (unit_text);
  GtkWidget *spin = gtk_spin_button_new_with_range (1, max, 1);

  gtk_spin_button_set_digits (GTK_SPIN_BUTTON (spin), digits);
  gtk_spin_button_set_numeric (GTK_SPIN_BUTTON (spin), TRUE);
  gtk_entry_set_activates_default (GTK_ENTRY (spin), TRUE);
  gtk_label_set_mnemonic_widget (GTK_LABEL (label), spin);
  gtk_widget_set_halign (label, GTK_ALIGN_END);
  gtk_widget_set_halign (unit, GTK_ALIGN_START);
  gtk_widget_set_hexpand (spin, TRUE);

  gtk_grid_attach (grid, label, 0, row, 1, 1);
  gtk_grid_attach (grid, spin, 1, row, 1, 1);
  gtk_grid_attach (grid, unit, 2, row, 1, 1);

  g_signal_connect (spin, "value-changed",
                    G_CALLBACK (bitmap_dialog_changed), dlg);

  return GTK_SPIN_BUTTON (spin);
}


/**
 * dia_export_bitmap_ask_scale:
 * @parent: the window to put the dialog on
 * @data: the diagram to export
 * @scale: (out): the scale chosen
 *
 * Asks for the size of the image to export, starting with the resolution
 * used last time.
 *
 * Returns: %FALSE if the export got cancelled
 */
gboolean
dia_export_bitmap_ask_scale (GtkWindow   *parent,
                             DiagramData *data,
                             double      *scale)
{
  BitmapSizeDialog dlg = { 0, };
  GtkWidget *dialog;
  GtkWidget *grid;
  GtkWidget *hint;
  double max_px;
  int response;

  g_return_val_if_fail (data != NULL && scale != NULL, FALSE);

  *scale = 1.0;

  bitmap_base_size (data, &dlg.base_w, &dlg.base_h);
  if (dlg.base_w <= 0.0 && dlg.base_h <= 0.0) {
    /* empty diagram, nothing to choose */
    return TRUE;
  }

  dlg.max_scale = bitmap_max_scale (dlg.base_w, dlg.base_h);
  dlg.scale = CLAMP (persistence_register_real ((char *) SCALE_ROLE, 1.0),
                     BITMAP_MIN_SCALE,
                     dlg.max_scale);

  dialog = gtk_dialog_new_with_buttons (_("Bitmap Export Options"),
                                        parent,
                                        GTK_DIALOG_MODAL |
                                        GTK_DIALOG_DESTROY_WITH_PARENT,
                                        _("_Cancel"), GTK_RESPONSE_CANCEL,
                                        _("_Export"), GTK_RESPONSE_ACCEPT,
                                        NULL);
  gtk_dialog_set_default_response (GTK_DIALOG (dialog), GTK_RESPONSE_ACCEPT);
  gtk_window_set_resizable (GTK_WINDOW (dialog), FALSE);
  gtk_window_set_role (GTK_WINDOW (dialog), "export_bitmap_options");

  grid = gtk_grid_new ();
  gtk_grid_set_row_spacing (GTK_GRID (grid), 6);
  gtk_grid_set_column_spacing (GTK_GRID (grid), 12);
  gtk_container_set_border_width (GTK_CONTAINER (grid), 12);

  max_px = BITMAP_MAX_SIDE;
  dlg.width = bitmap_dialog_add_row (GTK_GRID (grid), 0,
                                     _("Image _width:"), _("pixels"),
                                     max_px, 0, &dlg);
  dlg.height = bitmap_dialog_add_row (GTK_GRID (grid), 1,
                                      _("Image _height:"), _("pixels"),
                                      max_px, 0, &dlg);
  dlg.dpi = bitmap_dialog_add_row (GTK_GRID (grid), 2,
                                   _("_Resolution:"), _("dpi"),
                                   dlg.max_scale * BITMAP_PX_PER_CM * CM_PER_INCH,
                                   0, &dlg);
  /* the resolution can be below 1 for huge diagrams */
  gtk_spin_button_set_range (dlg.dpi,
                             BITMAP_MIN_SCALE * BITMAP_PX_PER_CM * CM_PER_INCH,
                             dlg.max_scale * BITMAP_PX_PER_CM * CM_PER_INCH);

  /* without extent in one direction that side is always one pixel */
  gtk_widget_set_sensitive (GTK_WIDGET (dlg.width), dlg.base_w > 0.0);
  gtk_widget_set_sensitive (GTK_WIDGET (dlg.height), dlg.base_h > 0.0);

  hint = gtk_label_new (_("The aspect ratio of the diagram is kept. The "
                          "resolution refers to the size of the diagram "
                          "on paper."));
  gtk_label_set_line_wrap (GTK_LABEL (hint), TRUE);
  gtk_label_set_max_width_chars (GTK_LABEL (hint), 40);
  gtk_label_set_xalign (GTK_LABEL (hint), 0.0);
  gtk_style_context_add_class (gtk_widget_get_style_context (hint),
                               "dim-label");
  gtk_grid_attach (GTK_GRID (grid), hint, 0, 3, 3, 1);

  gtk_box_pack_start (GTK_BOX (gtk_dialog_get_content_area (GTK_DIALOG (dialog))),
                      grid, TRUE, TRUE, 0);
  gtk_widget_show_all (grid);

  bitmap_dialog_sync (&dlg, NULL);
  gtk_widget_grab_focus (GTK_WIDGET (dlg.base_w > 0.0 ? dlg.width : dlg.height));

  response = gtk_dialog_run (GTK_DIALOG (dialog));

  if (response == GTK_RESPONSE_ACCEPT) {
    /* take a value typed but not yet confirmed with enter/tab into account */
    gtk_spin_button_update (dlg.width);
    gtk_spin_button_update (dlg.height);
    gtk_spin_button_update (dlg.dpi);

    *scale = dlg.scale;
    persistence_set_real ((char *) SCALE_ROLE, dlg.scale);
  }

  gtk_widget_destroy (dialog);

  return response == GTK_RESPONSE_ACCEPT;
}


/**
 * dia_export_bitmap_with_scale:
 * @ef: a bitmap export filter, see dia_export_filter_is_bitmap()
 * @data: the diagram to export
 * @ctx: the context for messages
 * @filename: the file to write
 * @diafilename: the name of the diagram
 * @scale: 1.0 for the default resolution of 20 pixel per cm
 *
 * Export with a different resolution
 */
void
dia_export_bitmap_with_scale (DiaExportFilter *ef,
                              DiagramData     *data,
                              DiaContext      *ctx,
                              const char      *filename,
                              const char      *diafilename,
                              double           scale)
{
  float scaling;

  g_return_if_fail (ef != NULL && data != NULL);

  if (!isfinite (scale) || scale <= 0.0) {
    scale = 1.0;
  }

  /* The bitmap exporters take their resolution from the page scaling and
   * nothing else, so it's scaled for the time of the export. (Like copying
   * to the clipboard does with the zoom of the display.) */
  scaling = data->paper.scaling;
  data->paper.scaling = scaling * scale;

  ef->export_func (data, ctx, filename, diafilename, ef->user_data);

  data->paper.scaling = scaling;
}

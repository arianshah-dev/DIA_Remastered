/* Dia -- an diagram creation/manipulation program
 * Copyright (C) 1998 Alexander Larsson
 *
 * diacairo.c -- Cairo based export plugin for dia
 * Copyright (C) 2004, Hans Breuer, <Hans@Breuer.Org>
 *   based on wpg.c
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

#define G_LOG_DOMAIN "DiaCairo"

#include "config.h"

#include <glib/gi18n-lib.h>

#include <stdio.h>
#include <string.h>
#include <math.h>

#include <errno.h>
#include <glib.h>
#include <glib/gstdio.h>

#include <cairo.h>
/* some backend headers, win32 missing in official Cairo */
#include <cairo-svg.h>
#ifdef  CAIRO_HAS_PS_SURFACE
#include <cairo-ps.h>
#endif
#ifdef  CAIRO_HAS_PDF_SURFACE
#include <cairo-pdf.h>
#endif
#ifdef CAIRO_HAS_WIN32_SURFACE
#include <cairo-win32.h>
/* avoid namespace collisions */
#endif
#ifdef CAIRO_HAS_SCRIPT_SURFACE
#include <cairo-script.h>
#endif

#include <pango/pangocairo.h>

#include "geometry.h"
#include "dia_image.h"
#include "diarenderer.h"
#include "filter.h"
#include "plug-ins.h"

#include "diacairo.h"
#include "diacairo-print.h"
#include "message.h"



#if DIA_CAIRO_CAN_EMF
/*
 * GDI notes the bounds of all that is drawn into a metafile. With arrow
 * heads, text and wide lines near the border they go a few millimetres
 * beyond the diagram's extents, which the frame (the picture's size in
 * 0.01 mm) was made from: programs showing the picture cut that off.
 * Grow the frame to everything drawn.
 */
static HENHMETAFILE
_emf_frame_to_bounds (HENHMETAFILE hEmf)
{
  UINT size = GetEnhMetaFileBits (hEmf, 0, NULL);
  ENHMETAHEADER *header;
  HENHMETAFILE grown;
  BYTE *bits;

  if (size < sizeof (ENHMETAHEADER)) {
    return hEmf;
  }
  bits = g_new (BYTE, size);
  if (GetEnhMetaFileBits (hEmf, size, bits) != size) {
    g_clear_pointer (&bits, g_free);
    return hEmf;
  }

  header = (ENHMETAHEADER *) bits;
  if (header->szlDevice.cx > 0 && header->szlDevice.cy > 0 &&
      header->rclBounds.right > header->rclBounds.left &&
      header->rclBounds.bottom > header->rclBounds.top) {
    /* 0.01 mm per pixel of the reference device */
    double x = 100.0 * header->szlMillimeters.cx / header->szlDevice.cx;
    double y = 100.0 * header->szlMillimeters.cy / header->szlDevice.cy;
    RECTL *frame = &header->rclFrame;

    frame->left = MIN (frame->left, (LONG) floor (header->rclBounds.left * x));
    frame->top = MIN (frame->top, (LONG) floor (header->rclBounds.top * y));
    frame->right = MAX (frame->right, (LONG) ceil ((header->rclBounds.right + 1) * x));
    frame->bottom = MAX (frame->bottom, (LONG) ceil ((header->rclBounds.bottom + 1) * y));
  }

  grown = SetEnhMetaFileBits (size, bits);
  g_clear_pointer (&bits, g_free);
  if (grown == NULL) {
    return hEmf;
  }
  DeleteEnhMetaFile (hEmf);
  return grown;
}
#endif


/* dia export funtion */
gboolean
cairo_export_data (DiagramData *data,
                   DiaContext  *ctx,
                   const gchar *filename,
                   const gchar *diafilename,
                   void        *user_data)
{
  DiaCairoRenderer *renderer;
  FILE *file;
  real width, height;
  OutputKind kind = (OutputKind) user_data;
  /* the passed in filename is in GLib's filename encoding: UTF-8 on Windows,
   * which is also what cairo takes since 1.15.10. Older cairo versions want
   * the system code page there. */
  gchar *filename_crt = (gchar *) filename;
#if DIA_CAIRO_CAN_EMF
  HDC hFileDC = NULL;
#endif

  if (kind != OUTPUT_CLIPBOARD) {
    file = g_fopen(filename, "wb"); /* "wb" for binary! */

    if (file == NULL) {
      dia_context_add_message_with_errno (ctx, errno, _("Can't open output file %s."),
                                          dia_message_filename (filename));
      return FALSE;
    }
    fclose (file);
#if defined G_OS_WIN32 && CAIRO_VERSION < CAIRO_VERSION_ENCODE (1, 15, 10)
    filename_crt =  g_locale_from_utf8 (filename, -1, NULL, NULL, NULL);
    if (!filename_crt) {
      dia_context_add_message(ctx, _("Can't convert output filename '%s' to locale encoding.\n"
				     "Please choose a different name to save with Cairo.\n"),
			      dia_context_get_filename(ctx));
      return FALSE;
    }
#endif
  } /* != CLIPBOARD */
  renderer = g_object_new (DIA_CAIRO_TYPE_RENDERER, NULL);
  renderer->dia = data; /* FIXME: not sure if this a good idea */
  renderer->scale = 1.0;

  switch (kind) {
#ifdef CAIRO_HAS_PS_SURFACE
  case OUTPUT_PS :
    width  = data->paper.width * (72.0 / 2.54) + 0.5;
    height = data->paper.height * (72.0 / 2.54) + 0.5;
    renderer->scale = data->paper.scaling * (72.0 / 2.54);
    DIAG_NOTE(g_message ("PS Surface %dx%d\n", (int)width, (int)height));
    renderer->surface = cairo_ps_surface_create (filename_crt,
                                                 width, height); /*  in points? */
    /* maybe we should increase the resolution here as well */
    break;
  case OUTPUT_EPS :
    /* for EPS, create the whole diagram as one page */
    width = (data->extents.right - data->extents.left) * (72.0 / 2.54);
    height = (data->extents.bottom - data->extents.top) * (72.0 / 2.54);
    renderer->scale = data->paper.scaling * (72.0 / 2.54);
    renderer->surface = cairo_ps_surface_create (filename_crt, width, height);
    cairo_ps_surface_set_eps (renderer->surface, TRUE);
    break;
#endif
#if defined CAIRO_HAS_PNG_SURFACE || defined CAIRO_HAS_PNG_FUNCTIONS
  case OUTPUT_PNGA :
    renderer->with_alpha = TRUE;
    /* fall through */
  case OUTPUT_PNG :
    /* quite arbitrary, but consistent with ../pixbuf ;-) */
    renderer->scale = 20.0 * data->paper.scaling;
    width  = ceil((data->extents.right - data->extents.left) * renderer->scale) + 1;
    height = ceil((data->extents.bottom - data->extents.top) * renderer->scale) + 1;
    DIAG_NOTE(g_message ("PNG Surface %dx%d\n", (int)width, (int)height));
    /* use case screwed by API shakeup. We need to special case */
    renderer->surface = cairo_image_surface_create(
						CAIRO_FORMAT_ARGB32,
						(int)width, (int)height);
    /* an extra refernce to make it survive end_render():cairo_surface_destroy() */
    cairo_surface_reference(renderer->surface);
    break;
#endif
#ifdef CAIRO_HAS_PDF_SURFACE
  case OUTPUT_PDF :
#define DPI 300.0 /* 600.0? */
    /* I just don't get how the scaling is supposed to work, dpi versus page size ? */
    renderer->scale = data->paper.scaling * (72.0 / 2.54);
    /* Dia's paper.width already contains the scale, cairo needs it without
     * Similar for margins, Dia's without, but cairo wants them. The full
     * extents don't matter here, because we do cairo_pdf_set_size() for every page.
     */
    width = (data->paper.lmargin + data->paper.width * data->paper.scaling + data->paper.rmargin)
          * (72.0 / 2.54) + 0.5;
    height = (data->paper.tmargin + data->paper.height * data->paper.scaling + data->paper.bmargin)
           * (72.0 / 2.54) + 0.5;
    DIAG_NOTE(g_message ("PDF Surface %dx%d\n", (int)width, (int)height));
    renderer->surface = cairo_pdf_surface_create (filename_crt,
                                                  width, height);
    cairo_surface_set_fallback_resolution (renderer->surface, DPI, DPI);
#undef DPI
    break;
#endif
  case OUTPUT_SVG :
    /* quite arbitrary, but consistent with ../pixbuf ;-) */
    renderer->scale = 20.0 * data->paper.scaling;
    width  = ceil((data->extents.right - data->extents.left) * renderer->scale) + 1;
    height = ceil((data->extents.bottom - data->extents.top) * renderer->scale) + 1;
    DIAG_NOTE(g_message ("SVG Surface %dx%d\n", (int)width, (int)height));
    /* use case screwed by API shakeup. We need to special case */
    renderer->surface = cairo_svg_surface_create(
						filename_crt,
						(int)width, (int)height);
    break;
#ifdef CAIRO_HAS_SCRIPT_SURFACE
  case OUTPUT_CAIRO_SCRIPT :
    /* quite arbitrary, but consistent with ../pixbuf ;-) */
    renderer->scale = 20.0 * data->paper.scaling;
    width  = (data->extents.right - data->extents.left) * renderer->scale + 0.5;
    height = (data->extents.bottom - data->extents.top) * renderer->scale + 0.5;
    DIAG_NOTE(g_message ("CairoScript Surface %dx%d\n", (int)width, (int)height));
    {
      cairo_device_t *csdev = cairo_script_create (filename_crt);
      cairo_script_set_mode (csdev, CAIRO_SCRIPT_MODE_ASCII);
      renderer->surface = cairo_script_surface_create(csdev, CAIRO_CONTENT_COLOR_ALPHA,
						      width, height);
      cairo_device_destroy (csdev);
    }
    break;
#endif
  /* finally cairo can render to MetaFiles */
#if DIA_CAIRO_CAN_EMF
  case OUTPUT_EMF :
  case OUTPUT_WMF : /* different only on close/'play' */
  case OUTPUT_CLIPBOARD :
    /* NOT: renderer->with_alpha = TRUE; */
    {
      /* A metafile is drawn in the pixels of its reference device, the
       * screen, and shown in its frame (the diagram's size in 0.01 mm)
       * with that screen's pixels per millimetre. Draw with exactly that
       * scale: the fixed factor used before made pasted diagrams too big
       * or too small depending on the screen and its scaling (125%,
       * 150%, ...), and on two screens it cut parts off.
       * What lies outside of the screen's area is clipped away, so a
       * diagram larger than that is made smaller to fit. */
      HDC hdc_ref = GetDC (NULL);
      double width_px = GetDeviceCaps (hdc_ref, HORZRES);
      double height_px = GetDeviceCaps (hdc_ref, VERTRES);
      double width_mm = GetDeviceCaps (hdc_ref, HORZSIZE);
      double diagram_width = (data->extents.right - data->extents.left) * data->paper.scaling;
      double diagram_height = (data->extents.bottom - data->extents.top) * data->paper.scaling;
      double px_per_cm;
      double fit = 1.0;
      RECT bbox;

      if (width_px > 0 && width_mm > 0) {
        px_per_cm = 10.0 * width_px / width_mm;
      } else {
        px_per_cm = GetDeviceCaps (hdc_ref, LOGPIXELSX) / 2.54;
      }
      /* with room for what goes beyond the extents, see
       * _emf_frame_to_bounds() */
      if (diagram_width > 0 && width_px > 0) {
        fit = MIN (fit, 0.9 * width_px / (diagram_width * px_per_cm));
      }
      if (diagram_height > 0 && height_px > 0) {
        fit = MIN (fit, 0.9 * height_px / (diagram_height * px_per_cm));
      }

      /* CreateEnhMetaFile() takes 0.01 mm */
      bbox.left = 0;
      bbox.top = 0;
      bbox.right = (LONG) (diagram_width * fit * 1000.0);
      bbox.bottom = (LONG) (diagram_height * fit * 1000.0);
      hFileDC = CreateEnhMetaFile (hdc_ref, NULL, &bbox, "DiaCairo\0Diagram\0");
      ReleaseDC (NULL, hdc_ref);

      renderer->surface = cairo_win32_printing_surface_create (hFileDC);
      renderer->scale = px_per_cm * fit * data->paper.scaling;
    }
    break;
#else
  case OUTPUT_EMF:
  case OUTPUT_WMF:
  case OUTPUT_CLIPBOARD:
    g_return_val_if_reached (FALSE);
#endif
  default :
    /* quite arbitrary, but consistent with ../pixbuf ;-) */
    renderer->scale = 20.0 * data->paper.scaling;
    width  = ceil((data->extents.right - data->extents.left) * renderer->scale) + 1;
    height = ceil((data->extents.bottom - data->extents.top) * renderer->scale) + 1;
    DIAG_NOTE(g_message ("Image Surface %dx%d\n", (int)width, (int)height));
    renderer->surface = cairo_image_surface_create (CAIRO_FORMAT_A8, (int)width, (int)height);
  }

  /* use extents */
  DIAG_NOTE(g_message("export_data extents %f,%f -> %f,%f",
            data->extents.left, data->extents.top, data->extents.right, data->extents.bottom));

  if (OUTPUT_PDF == kind)
    data_render_paginated(data, DIA_RENDERER(renderer), NULL);
  else
    data_render(data, DIA_RENDERER(renderer), NULL, NULL, NULL);

#if defined CAIRO_HAS_PNG_FUNCTIONS
  if (OUTPUT_PNGA == kind || OUTPUT_PNG == kind)
    {
      cairo_surface_write_to_png(renderer->surface, filename_crt);
      cairo_surface_destroy(renderer->surface);
    }
#endif
#if DIA_CAIRO_CAN_EMF
  if (OUTPUT_EMF == kind) {
    FILE* f = g_fopen(filename, "wb");
    HENHMETAFILE hEmf = _emf_frame_to_bounds (CloseEnhMetaFile (hFileDC));
    UINT nSize = GetEnhMetaFileBits (hEmf, 0, NULL);
    BYTE* pData = g_new(BYTE, nSize);
    nSize = GetEnhMetaFileBits (hEmf, nSize, pData);
    if (f) {
      fwrite(pData,1,nSize,f);
      fclose(f);
    } else {
      dia_context_add_message(ctx, _("Can't write %d bytes to %s"), nSize, filename);
    }
    DeleteEnhMetaFile (hEmf);
    g_clear_pointer (&pData, g_free);
  } else if (OUTPUT_WMF == kind) {
    FILE* f = g_fopen(filename, "wb");
    HENHMETAFILE hEmf = _emf_frame_to_bounds (CloseEnhMetaFile (hFileDC));
    HDC hdc = GetDC(NULL);
    UINT nSize = GetWinMetaFileBits (hEmf, 0, NULL, MM_ANISOTROPIC, hdc);
    BYTE* pData = g_new(BYTE, nSize);
    nSize = GetWinMetaFileBits (hEmf, nSize, pData, MM_ANISOTROPIC, hdc);
    if (f) {
      /* FIXME: write the placeable header */
      fwrite(pData,1,nSize,f);
      fclose(f);
    } else {
      dia_context_add_message(ctx, _("Can't write %d bytes to %s"), nSize, filename);
    }
    ReleaseDC(NULL, hdc);
    DeleteEnhMetaFile (hEmf);
    g_clear_pointer (&pData, g_free);
  } else if (OUTPUT_CLIPBOARD == kind) {
    HENHMETAFILE hEmf = _emf_frame_to_bounds (CloseEnhMetaFile (hFileDC));
    gboolean copied = FALSE;

    /* Close the clipboard whatever happened after opening it: an open
     * clipboard blocks copy and paste in every other program */
    if (OpenClipboard (NULL)) {
      if (EmptyClipboard () && SetClipboardData (CF_ENHMETAFILE, hEmf)) {
        copied = TRUE; /* data now owned by clipboard */
      }
      CloseClipboard ();
    }
    if (!copied) {
      dia_context_add_message(ctx, _("Clipboard copy failed"));
      DeleteEnhMetaFile (hEmf);
    }
  }
#endif
  g_clear_object (&renderer);
  if (filename != filename_crt)
    g_clear_pointer (&filename_crt, g_free);
  return TRUE;
}

G_GNUC_UNUSED /* keep implmentation for reference, see bug 599401 */
static gboolean
export_print_data (DiagramData *data, DiaContext *ctx,
		   const gchar *filename_utf8, const gchar *diafilename,
		   void* user_data)
{
  OutputKind kind = (OutputKind)user_data;
  GtkPrintOperation *op = create_print_operation (data, filename_utf8);
  GtkPrintOperationResult res;
  GError *error = NULL;

# ifdef CAIRO_HAS_PDF_SURFACE
  /* as of this writing the only format Gtk+ supports here is PDF */
  g_assert (OUTPUT_PDF == kind);
# endif

  if (!data) {
    dia_context_add_message(ctx, _("Nothing to print"));
    return FALSE;
  }

  gtk_print_operation_set_export_filename (op, filename_utf8 ? filename_utf8 : "output.pdf");
  res = gtk_print_operation_run (op, GTK_PRINT_OPERATION_ACTION_EXPORT, NULL, &error);

  if (GTK_PRINT_OPERATION_RESULT_ERROR == res) {
    dia_context_add_message (ctx, "%s", error->message);
    g_clear_error (&error);
    return FALSE;
  }

  return TRUE;
}

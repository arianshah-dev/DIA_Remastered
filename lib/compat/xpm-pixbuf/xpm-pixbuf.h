/* Dia Remastered -- fallback for the xpm-pixbuf helper library
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Dia uses the small xpm-pixbuf library (https://gitlab.gnome.org/ZanderBrown/xpm-pixbuf)
 * to turn the XPM icons that are compiled into the program and its object
 * libraries into GdkPixbufs.  When that library can neither be found on the
 * system nor fetched as a meson subproject (e.g. on offline build machines)
 * this minimal, API compatible replacement is used instead.
 */

#pragma once

#include <gdk-pixbuf/gdk-pixbuf.h>

G_BEGIN_DECLS

GdkPixbuf *xpm_pixbuf_load (const char **data);

G_END_DECLS

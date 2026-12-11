/* vim:set et ai sw=2 sts=2: */
/*-
 * Copyright (c) 2026 The Xfce development team
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2 of
 * the License, or (at your option) any later version.
 */

#ifndef __TIME_OUT_IDLE_H__
#define __TIME_OUT_IDLE_H__

#include <glib.h>

G_BEGIN_DECLS

gboolean time_out_idle_is_available (void);
gint     time_out_idle_get_seconds  (void);
void     time_out_idle_shutdown     (void);

G_END_DECLS

#endif /* !__TIME_OUT_IDLE_H__ */

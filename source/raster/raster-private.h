//
// Copyright 2026 Uddhav Phatak <uddhavphatak@gmail.com>
//
// Licensed under Apache License v2.0.  See the file "LICENSE" for more
// information.
//

#ifndef RASTER_PRIVATE_H
#define RASTER_PRIVATE_H

#include "../pdf/parser.h"
#include <cups/raster.h>

// Output formats
typedef enum pdfrip_format_e
{
  PDFRIP_FORMAT_PNG,			// One PNG file per page (image/png)
  PDFRIP_FORMAT_PWG,			// PWG Raster (image/pwg-raster)
  PDFRIP_FORMAT_APPLE,			// Apple Raster (image/urf)
  PDFRIP_FORMAT_CUPS			// CUPS Raster (application/vnd.cups-raster)
} pdfrip_format_t;

// Options for a raster job, NULL strings select the default
typedef struct pdfrip_raster_options_s
{
  pdfrip_format_t	format;		// PWG, Apple, or CUPS Raster
  const char		*type;		// "black_1", "sgray_8", or "srgb_8" (default)
  int			xdpi, ydpi;	// Resolution in DPI
  const char		*media;		// Media size name or NULL for the page size
  const char		*print_scaling;	// "auto" (default), "auto-fit", "fill",
					// "fit", or "none"
  const char		*sides;		// "one-sided" (default),
					// "two-sided-long-edge", or
					// "two-sided-short-edge"
  const char		*sheet_back;	// Back side transform: "normal" (default),
					// "flipped", "rotated", or "manual-tumble"
} pdfrip_raster_options_t;

typedef struct pdfrip_raster_s pdfrip_raster_t;

bool		raster_get_format(const char *mime_type, pdfrip_format_t *format);
const char	*raster_get_extension(pdfrip_format_t format);

bool		raster_check_options(const pdfrip_raster_options_t *options);
pdfrip_raster_t	*raster_start_job(int fd, const pdfrip_raster_options_t *options, unsigned num_pages);
bool		raster_write_page(pdfrip_raster_t *ras, pdfrip_page_t *page);
bool		raster_end_job(pdfrip_raster_t *ras);

#endif // RASTER_PRIVATE_H

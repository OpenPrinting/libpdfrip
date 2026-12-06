//
// Copyright 2026 Uddhav Phatak <uddhavphatak@gmail.com>
//
// Licensed under Apache License v2.0.  See the file "LICENSE" for more
// information.
//

#include "raster-private.h"
#include "../cairo/cairo-private.h"
#include <strings.h>

// Raster job
struct pdfrip_raster_s
{
  pdfrip_raster_options_t options;	// Job options
  cups_raster_t		*stream;	// Raster stream
  bool			fixed_media;	// Print every page on "media"?
  pwg_media_t		media;		// Media size from the options
  char			media_name[128];// PWG name of the media size
  unsigned		num_pages,	// Number of pages in the job
			page;		// Number of pages written
  unsigned char		*line;		// Output line
  size_t		line_size;	// Allocated size of the line
  unsigned char		threshold[16][16];
					// Ordered dither thresholds for black_1
};

// Output formats, indexed by pdfrip_format_t
static const struct
{
  const char	*mime_type;		// MIME media type
  const char	*extension;		// Filename extension
} raster_formats[] =
{
  { "image/png",			"png" },
  { "image/pwg-raster",			"pwg" },
  { "image/urf",			"urf" },
  { "application/vnd.cups-raster",	"ras" }
};

static void	raster_convert_line(pdfrip_raster_t *ras, const cups_page_header2_t *header, unsigned y, const uint32_t *pixels);
static pwg_media_t *raster_get_media(const char *name);
static bool	raster_is_keyword(const char *value, const char * const *keywords);
static void	raster_place_page(pdfrip_raster_t *ras, pdfrip_page_t *page, const cups_page_header2_t *header, p2c_placement_t *place);
static void	raster_set_defaults(pdfrip_raster_options_t *options);


//
// 'raster_get_format()' - Get the output format for a MIME media type.
//

bool					  // O - `true` if supported, `false` otherwise
raster_get_format(
    const char      *mime_type,		// I - MIME media type
    pdfrip_format_t *format)		// O - Output format
{
  for (size_t i = 0; i < sizeof(raster_formats) / sizeof(raster_formats[0]); i ++)
  {
    if (!strcasecmp(mime_type, raster_formats[i].mime_type))
    {
      *format = (pdfrip_format_t)i;
      return (true);
    }
  }

  return (false);
}

//
// 'raster_get_extension()' - Get the filename extension of an output format.
//

const char *				  // O - Extension without the dot
raster_get_extension(
    pdfrip_format_t format)		// I - Output format
{
  return (raster_formats[format].extension);
}

//
// 'raster_check_options()' - Check the options of a raster job.
//
// Errors are reported on stderr.  raster_start_job() checks the options too,
// this allows checking them before creating the output file.
//

bool					  // O - `true` if valid, `false` otherwise
raster_check_options(
    const pdfrip_raster_options_t *options)
					// I - Job options
{
  static const char * const types[] =	// Supported raster types
  {
    "black_1", "sgray_8", "srgb_8", NULL
  };
  static const char * const scalings[] =// Supported print scaling values
  {
    "auto", "auto-fit", "fill", "fit", "none", NULL
  };
  pdfrip_raster_options_t opts = *options;
					// Options with defaults
  pwg_media_t		*media;		// Media size
  cups_page_header2_t	header;		// Header to check the options


  raster_set_defaults(&opts);

  if (opts.format != PDFRIP_FORMAT_PWG && opts.format != PDFRIP_FORMAT_APPLE && opts.format != PDFRIP_FORMAT_CUPS)
  {
    fprintf(stderr, "ERROR: The output format is not a raster format.\n");
    return (false);
  }

  if (!raster_is_keyword(opts.type, types))
  {
    fprintf(stderr, "ERROR: Unsupported raster type '%s', use black_1, sgray_8, or srgb_8.\n", opts.type);
    return (false);
  }

  if (opts.format == PDFRIP_FORMAT_APPLE)
  {
    // Apple Raster has no 1-bit color space and a single resolution value
    if (!strcmp(opts.type, "black_1"))
    {
      fprintf(stderr, "ERROR: Apple Raster does not support black_1, use sgray_8 or srgb_8.\n");
      return (false);
    }

    if (opts.xdpi != opts.ydpi)
    {
      fprintf(stderr, "ERROR: Apple Raster needs the same horizontal and vertical resolution.\n");
      return (false);
    }
  }

  if (!raster_is_keyword(opts.print_scaling, scalings))
  {
    fprintf(stderr, "ERROR: Unsupported print scaling '%s', use auto, auto-fit, fill, fit, or none.\n", opts.print_scaling);
    return (false);
  }

  if (opts.media)
  {
    if ((media = raster_get_media(opts.media)) == NULL)
    {
      fprintf(stderr, "ERROR: Unknown media size '%s'.\n", opts.media);
      return (false);
    }
  }
  else
  {
    media = pwgMediaForPWG("na_letter_8.5x11in");
  }

  // Let libcups check the resolution, sides, and sheet-back values
  if (!cupsRasterInitPWGHeader(&header, media, opts.type, opts.xdpi, opts.ydpi, opts.sides, opts.sheet_back))
  {
    fprintf(stderr, "ERROR: Bad raster options: %s\n", cupsRasterErrorString());
    return (false);
  }

  return (true);
}

//
// 'raster_start_job()' - Start writing a CUPS, PWG, or Apple raster job.
//
// The job is written to "fd", which is not closed by raster_end_job().
// "num_pages" is the number of pages raster_write_page() will be called for,
// Apple Raster stores it in the file header.
//

pdfrip_raster_t *			  // O - Raster job or NULL on error
raster_start_job(
    int                           fd,	// I - File to write to
    const pdfrip_raster_options_t *options,
					// I - Job options
    unsigned                      num_pages)
					// I - Number of pages in the job
{
  pdfrip_raster_t	*ras;		// Raster job
  pwg_media_t		*media;		// Media size
  cups_mode_t		mode;		// Raster stream mode


  if (!raster_check_options(options))
    return (NULL);

  if ((ras = calloc(1, sizeof(pdfrip_raster_t))) == NULL)
  {
    fprintf(stderr, "ERROR: Unable to allocate memory for the raster job.\n");
    return (NULL);
  }

  ras->options   = *options;
  ras->num_pages = num_pages;

  raster_set_defaults(&ras->options);

  if (ras->options.format == PDFRIP_FORMAT_PWG)
    mode = CUPS_RASTER_WRITE_PWG;
  else if (ras->options.format == PDFRIP_FORMAT_APPLE)
    mode = CUPS_RASTER_WRITE_APPLE;
  else
    mode = CUPS_RASTER_WRITE;

  if (ras->options.media && (media = raster_get_media(ras->options.media)) != NULL)
  {
    // Keep a copy, libcups reuses its buffer for custom sizes
    snprintf(ras->media_name, sizeof(ras->media_name), "%s", media->pwg);

    ras->media        = *media;
    ras->media.pwg    = ras->media_name;
    ras->media.legacy = NULL;
    ras->media.ppd    = NULL;
    ras->fixed_media  = true;
  }

  // 16x16 Bayer matrix: the bit-reversed interleave of the bits of (x ^ y)
  // and y.  A gray value below the threshold is black, so gray level g makes
  // (255 - g) / 255 of the pixels black.
  for (unsigned y = 0; y < 16; y ++)
  {
    for (unsigned x = 0; x < 16; x ++)
    {
      unsigned bayer = 0;		// Matrix value (0-255)

      for (unsigned bit = 0; bit < 4; bit ++)
        bayer = (bayer << 2) | (((x ^ y) >> bit) & 1) << 1 | ((y >> bit) & 1);

      ras->threshold[y][x] = (unsigned char)(((bayer + 1) * 255 + 255) / 256);
    }
  }

  if ((ras->stream = cupsRasterOpen(fd, mode)) == NULL)
  {
    fprintf(stderr, "ERROR: Unable to start the raster stream: %s\n", cupsRasterErrorString());
    free(ras);
    return (NULL);
  }

  return (ras);
}

//
// 'raster_write_page()' - Render a page and write it to a raster job.
//

bool					  // O - `true` on success, `false` on error
raster_write_page(
    pdfrip_raster_t *ras,		// I - Raster job
    pdfrip_page_t   *page)		// I - Page
{
  cups_page_header2_t	header;		// Page header
  pwg_media_t		*media;		// Media size
  p2c_placement_t	place;		// Placement of the page
  cairo_matrix_t	matrix;		// User space to device matrix
  cairo_surface_t	*surface;	// Page image
  p2c_device_t		*dev;		// Device drawing the page
  const unsigned char	*pixels;	// Pixels of the page image
  int			stride;		// Bytes per row of the page image
  bool			back,		// Back side of a duplex sheet?
			ok;		// Status
  double		width, height;	// Page size in points


  if (!ras || !page)
    return (false);

  ras->page ++;

  if (ras->fixed_media)
  {
    media = &ras->media;
  }
  else
  {
    // Use the page size, libcups names it after a standard size within 0.5mm
    device_page_size(page, &width, &height);

    if ((media = pwgMediaForSize((int)(width * 2540.0 / 72.0 + 0.5), (int)(height * 2540.0 / 72.0 + 0.5))) == NULL)
    {
      fprintf(stderr, "ERROR: Unsupported size %gx%g points for page %u.\n", width, height, ras->page);
      return (false);
    }
  }

  back = strcmp(ras->options.sides, "one-sided") && !(ras->page & 1);

  if (!cupsRasterInitPWGHeader(&header, media, ras->options.type, ras->options.xdpi, ras->options.ydpi, ras->options.sides, back ? ras->options.sheet_back : NULL))
  {
    fprintf(stderr, "ERROR: Unable to set up page %u: %s\n", ras->page, cupsRasterErrorString());
    return (false);
  }

  header.NumCopies = 1;
  header.cupsInteger[CUPS_RASTER_PWG_TotalPageCount] = ras->num_pages;

  // libcups writes the PWG ImageBox fields from cupsImagingBBox
  header.cupsImagingBBox[2] = header.cupsPageSize[0];
  header.cupsImagingBBox[3] = header.cupsPageSize[1];

  if (g_verbose)
    fprintf(stderr, "DEBUG: Page %u: %s, %ux%u pixels, %s\n", ras->page, header.cupsPageSizeName, header.cupsWidth, header.cupsHeight, ras->options.type);

  raster_place_page(ras, page, &header, &place);

  surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, (int)header.cupsWidth, (int)header.cupsHeight);
  if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS)
  {
    fprintf(stderr, "ERROR: Unable to create a %ux%u pixel image for page %u: %s\n", header.cupsWidth, header.cupsHeight, ras->page, cairo_status_to_string(cairo_surface_status(surface)));
    cairo_surface_destroy(surface);
    return (false);
  }

  device_page_matrix(page, &place, &matrix);

  if ((dev = device_create_for_surface(page, surface, &matrix)) == NULL)
  {
    ok = false;
  }
  else
  {
    ok = pdfrip_render_page(dev, page);
    device_destroy(dev);
  }

  if (ok && ras->line_size < header.cupsBytesPerLine)
  {
    unsigned char *line = realloc(ras->line, header.cupsBytesPerLine);

    if (line)
    {
      ras->line      = line;
      ras->line_size = header.cupsBytesPerLine;
    }
    else
    {
      fprintf(stderr, "ERROR: Unable to allocate memory for a raster line.\n");
      ok = false;
    }
  }

  if (ok && !cupsRasterWriteHeader2(ras->stream, &header))
  {
    fprintf(stderr, "ERROR: Unable to write the header of page %u: %s\n", ras->page, cupsRasterErrorString());
    ok = false;
  }

  if (ok)
  {
    cairo_surface_flush(surface);

    pixels = cairo_image_surface_get_data(surface);
    stride = cairo_image_surface_get_stride(surface);

    for (unsigned y = 0; ok && y < header.cupsHeight; y ++)
    {
      raster_convert_line(ras, &header, y, (const uint32_t *)(pixels + (size_t)y * (size_t)stride));

      if (cupsRasterWritePixels(ras->stream, ras->line, header.cupsBytesPerLine) < header.cupsBytesPerLine)
      {
        fprintf(stderr, "ERROR: Unable to write page %u: %s\n", ras->page, cupsRasterErrorString());
        ok = false;
      }
    }
  }

  cairo_surface_destroy(surface);

  return (ok);
}

//
// 'raster_end_job()' - Finish a raster job and free it.
//

bool					  // O - `true` if every page was written
raster_end_job(pdfrip_raster_t *ras)	// I - Raster job
{
  bool	complete;			// Were all pages written?


  if (!ras)
    return (false);

  complete = ras->page == ras->num_pages;

  cupsRasterClose(ras->stream);
  free(ras->line);
  free(ras);

  return (complete);
}

//
// 'raster_get_media()' - Look up a PWG, legacy, or PPD media size name.
//

static pwg_media_t *			  // O - Media size or NULL if unknown
raster_get_media(const char *name)	// I - Media size name
{
  pwg_media_t	*media;			// Media size


  if ((media = pwgMediaForPWG(name)) == NULL && (media = pwgMediaForLegacy(name)) == NULL)
    media = pwgMediaForPPD(name);

  return (media && media->width > 0 && media->length > 0 ? media : NULL);
}

//
// 'raster_gray()' - Get the luminance of a Cairo RGB24 pixel.
//

static inline unsigned char		  // O - Gray value (0 = black)
raster_gray(uint32_t pixel)		// I - 0x00RRGGBB pixel
{
  return ((unsigned char)((31 * ((pixel >> 16) & 255) + 61 * ((pixel >> 8) & 255) + 8 * (pixel & 255) + 50) / 100));
}

//
// 'raster_convert_line()' - Convert a line of the page image to the color
//                           space and bit depth of the raster page.
//

static void
raster_convert_line(
    pdfrip_raster_t           *ras,	// I - Raster job
    const cups_page_header2_t *header,	// I - Page header
    unsigned                  y,	// I - Line number
    const uint32_t            *pixels)	// I - Cairo RGB24 pixels (0x00RRGGBB)
{
  unsigned char	*line = ras->line;	// Output pixels
  unsigned	x;			// Column


  switch (header->cupsColorSpace)
  {
    case CUPS_CSPACE_K :		// black_1, 1 is black
        {
          const unsigned char *threshold = ras->threshold[y & 15];

          memset(line, 0, header->cupsBytesPerLine);

          for (x = 0; x < header->cupsWidth; x ++)
          {
            if (raster_gray(pixels[x]) < threshold[x & 15])
              line[x / 8] |= (unsigned char)(0x80 >> (x & 7));
          }
        }
        break;

    case CUPS_CSPACE_SW :		// sgray_8, 0 is black
        for (x = 0; x < header->cupsWidth; x ++)
          line[x] = raster_gray(pixels[x]);
        break;

    default :				// srgb_8
        for (x = 0; x < header->cupsWidth; x ++, line += 3)
        {
          line[0] = (unsigned char)(pixels[x] >> 16);
          line[1] = (unsigned char)(pixels[x] >> 8);
          line[2] = (unsigned char)pixels[x];
        }
        break;
  }
}

//
// 'raster_is_keyword()' - Check whether a value is one of a list of keywords.
//

static bool				  // O - `true` if found, `false` otherwise
raster_is_keyword(
    const char         *value,		// I - Value
    const char * const *keywords)	// I - NULL-terminated keywords
{
  for (; *keywords; keywords ++)
  {
    if (!strcmp(value, *keywords))
      return (true);
  }

  return (false);
}

//
// 'raster_place_page()' - Position a page on the raster page.
//
// Without a media size the raster page has the size of the page.  Otherwise
// the page is turned to the orientation of the media, scaled as requested by
// "print-scaling", and centered.
//

static void
raster_place_page(
    pdfrip_raster_t           *ras,	// I - Raster job
    pdfrip_page_t             *page,	// I - Page
    const cups_page_header2_t *header,	// I - Page header
    p2c_placement_t           *place)	// O - Placement of the page
{
  const char	*scaling = ras->options.print_scaling;
  double	width, height,		// Page size in points
		media_width,		// Media width in points
		media_length,		// Media length in points
		fit_scale,		// Scaling to fit the media
		fill_scale,		// Scaling to fill the media
		temp;			// Swap variable


  memset(place, 0, sizeof(p2c_placement_t));

  place->xdpi   = header->HWResolution[0];
  place->ydpi   = header->HWResolution[1];
  place->width  = header->cupsWidth;
  place->height = header->cupsHeight;
  place->rotate = page->rotate;
  place->scale  = 1.0;

  // The back side transform from the printer's pwg-raster-document-sheet-back
  place->flip_x = header->cupsInteger[CUPS_RASTER_PWG_CrossFeedTransform] == 0xffffffffU;
  place->flip_y = header->cupsInteger[CUPS_RASTER_PWG_FeedTransform] == 0xffffffffU;

  if (!ras->fixed_media)
    return;

  device_page_size(page, &width, &height);

  media_width  = ras->media.width * 72.0 / 2540.0;
  media_length = ras->media.length * 72.0 / 2540.0;

  // Turn pages counter-clockwise to the orientation of the media, like the
  // IPP "landscape" orientation
  if ((width > height && media_width < media_length) || (width < height && media_width > media_length))
  {
    place->rotate = (place->rotate + 270) % 360;

    temp   = width;
    width  = height;
    height = temp;
  }

  fit_scale  = media_width / width < media_length / height ? media_width / width : media_length / height;
  fill_scale = media_width / width > media_length / height ? media_width / width : media_length / height;

  if (!strcmp(scaling, "fill"))
    place->scale = fill_scale;
  else if (!strcmp(scaling, "fit"))
    place->scale = fit_scale;
  else if (strcmp(scaling, "none") && (width > media_width || height > media_length))
    place->scale = fit_scale;		// "auto" and "auto-fit" shrink large pages

  place->x = (media_width - width * place->scale) / 2.0;
  place->y = (media_length - height * place->scale) / 2.0;
}

//
// 'raster_set_defaults()' - Set the default values of unset job options.
//

static void
raster_set_defaults(
    pdfrip_raster_options_t *options)	// I - Job options
{
  if (!options->type)
    options->type = "srgb_8";
  if (!options->print_scaling)
    options->print_scaling = "auto";
  if (!options->sides)
    options->sides = "one-sided";
  if (!options->sheet_back)
    options->sheet_back = "normal";
}

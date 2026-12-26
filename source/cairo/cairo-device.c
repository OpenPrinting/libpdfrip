//
// Copyright 2025 Yash Kumar Kasaudhan <vididvidid@gmail.com>
// Copyright 2025-2026 Uddhav Phatak <uddhavphatak@gmail.com>
//
// Licensed under Apache License v2.0.  See the file "LICENSE" for more
// information.
//

#include "cairo-private.h"

// --- Device LifeCycle Functions ---

//
// 'device_page_size()' - Get the size of the visible page area after the
//                        page /Rotate is applied.
//

void
device_page_size(pdfrip_page_t *page,	// I - Page
                 double        *width,	// O - Width in points
                 double        *height)	// O - Height in points
{
  double	w = page->mediaBox.x2 - page->mediaBox.x1,
		h = page->mediaBox.y2 - page->mediaBox.y1;
  bool		sideways = page->rotate == 90 || page->rotate == 270;

  *width  = sideways ? h : w;
  *height = sideways ? w : h;
}

//
// 'device_page_matrix()' - Compute the transform from PDF user space to device
//                          pixels for a page placed on an output surface.
//

void
device_page_matrix(
    pdfrip_page_t         *page,	// I - Page
    const p2c_placement_t *place,	// I - Placement on the output
    cairo_matrix_t        *matrix)	// O - User space to device matrix
{
  double	w = page->mediaBox.x2 - page->mediaBox.x1,
		h = page->mediaBox.y2 - page->mediaBox.y1;
  cairo_matrix_t m;			// Rotation or PDF to page matrix

  // Each step below is applied before the previous ones, i.e. the steps go
  // from device space towards PDF user space
  cairo_matrix_init_identity(matrix);

  // Mirror the output (back side of duplex sheets)
  if (place->flip_x)
  {
    cairo_matrix_translate(matrix, place->width, 0.0);
    cairo_matrix_scale(matrix, -1.0, 1.0);
  }

  if (place->flip_y)
  {
    cairo_matrix_translate(matrix, 0.0, place->height);
    cairo_matrix_scale(matrix, 1.0, -1.0);
  }

  // Points to pixels, then position and scale the rotated page
  cairo_matrix_scale(matrix, place->xdpi / 72.0, place->ydpi / 72.0);
  cairo_matrix_translate(matrix, place->x, place->y);
  cairo_matrix_scale(matrix, place->scale, place->scale);

  // Rotate the page clockwise, keeping its top-left corner at the origin
  switch (place->rotate)
  {
    case 90 :
        cairo_matrix_init(&m, 0.0, 1.0, -1.0, 0.0, h, 0.0);
        break;
    case 180 :
        cairo_matrix_init(&m, -1.0, 0.0, 0.0, -1.0, w, h);
        break;
    case 270 :
        cairo_matrix_init(&m, 0.0, -1.0, 1.0, 0.0, 0.0, w);
        break;
    default :
        cairo_matrix_init_identity(&m);
        break;
  }

  cairo_matrix_multiply(matrix, &m, matrix);

  // PDF user space has its origin at the bottom left of the page and y up
  cairo_matrix_init(&m, 1.0, 0.0, 0.0, -1.0, -page->mediaBox.x1, page->mediaBox.y2);
  cairo_matrix_multiply(matrix, &m, matrix);
}

//
// 'device_create()' - Create a device drawing a page to an ARGB image surface
//                     the size of the page at the given resolution.
//

p2c_device_t*				  // O - Device or NULL on error
device_create(pdfrip_page_t *page, 	// I - Page
	      int dpi)			// I - Resolution in DPI
{
  p2c_placement_t	place = { 0 };	// Page placement
  cairo_matrix_t	matrix;		// User space to device matrix
  cairo_surface_t	*surface;	// Image surface
  p2c_device_t		*dev;		// Device
  double		width, height;	// Page size in points

  // Calculate scale factor based on target DPI (PDF base is 72 DPI)
  double scale = dpi / 72.0;

  device_page_size(page, &width, &height);

  place.xdpi   = place.ydpi = dpi;
  place.rotate = page->rotate;
  place.scale  = 1.0;
  place.width  = (unsigned)(width * scale);
  place.height = (unsigned)(height * scale);

  if (g_verbose)
    fprintf(stderr, "DEBUG: Creating Cairo surface: %ux%u pixels (scale: %.2f)\n", place.width, place.height, scale);

  surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, (int)place.width, (int)place.height);
  if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS)
  {
    fprintf(stderr, "ERROR: Unable to create a %ux%u pixel surface: %s\n", place.width, place.height, cairo_status_to_string(cairo_surface_status(surface)));
    cairo_surface_destroy(surface);
    return (NULL);
  }

  device_page_matrix(page, &place, &matrix);

  dev = device_create_for_surface(page, surface, &matrix);

  // The device holds its own reference to the surface
  cairo_surface_destroy(surface);

  return (dev);
}

//
// 'device_create_for_surface()' - Create a device drawing a page to a surface.
//
// The surface is painted white and drawing is clipped to the visible page
// area.  "matrix" transforms PDF user space to surface coordinates, see
// device_page_matrix().
//

p2c_device_t *				  // O - Device or NULL on error
device_create_for_surface(
    pdfrip_page_t        *page,		// I - Page
    cairo_surface_t      *surface,	// I - Surface to draw to
    const cairo_matrix_t *matrix)	// I - User space to surface matrix
{
  p2c_device_t *dev = calloc(1, sizeof(p2c_device_t));
  if (!dev)
  {
    fprintf(stderr, "ERROR: Could not allocate memory for Cairo device.\n");
    return (NULL);
  }

  dev->num_fonts = 0;
  
  dev->page_obj = page->object; 

  dev->surface = cairo_surface_reference(surface);
  dev->cr      = cairo_create(surface);

  if (cairo_status(dev->cr) != CAIRO_STATUS_SUCCESS)
  {
    fprintf(stderr, "ERROR: Unable to draw to the surface: %s\n", cairo_status_to_string(cairo_status(dev->cr)));
    device_destroy(dev);
    return (NULL);
  }

  // Start with a blank sheet
  cairo_set_source_rgb(dev->cr, 1.0, 1.0, 1.0);
  cairo_paint(dev->cr);

  cairo_set_matrix(dev->cr, matrix);
  cairo_rectangle(dev->cr, page->mediaBox.x1, page->mediaBox.y1, page->mediaBox.x2 - page->mediaBox.x1, page->mediaBox.y2 - page->mediaBox.y1);
  cairo_clip(dev->cr);

  dev->gstack[0] = (graphics_state_t)
  {
    .fill_rgb = {0.0, 0.0, 0.0},
    .stroke_rgb = {0.0, 0.0, 0.0},
    .line_width = 1.0,
    .fill_alpha = 1.0,
    .stroke_alpha = 1.0,
    .text_leading = 0.0,
    .font_size = 1.0,
    .horiz_scaling = 1.0,
    .text_rendering_mode = 0,
    .fill_colorspace = CS_DEVICE_GRAY,
    .stroke_colorspace = CS_DEVICE_GRAY
  };

  // PDF gives every glyph an exact position and advance, so keep cairo from
  // rounding glyph metrics or grid-fitting outlines (this also reproduces the
  // output of poppler's Cairo backend).
  cairo_font_options_t *font_options = cairo_font_options_create();
  cairo_font_options_set_antialias(font_options, CAIRO_ANTIALIAS_GRAY);
  cairo_font_options_set_hint_style(font_options, CAIRO_HINT_STYLE_NONE);
  cairo_font_options_set_hint_metrics(font_options, CAIRO_HINT_METRICS_OFF);
  cairo_set_font_options(dev->cr, font_options);
  cairo_font_options_destroy(font_options);

  cairo_matrix_init_identity(&dev->gstack[0].text_matrix);
  cairo_matrix_init_identity(&dev->gstack[0].text_line_matrix);
  dev->gstack_ptr = 0;

  // PDF lines are 1 unit wide by default, cairo lines are 2
  device_set_line_width(dev, 1.0);

  return (dev);
}

//
// 'p2c_font_destroy()' - destroy the Font Glyphs
//

void
p2c_font_destroy(p2c_font_t *font)
{
  if (!font)
    return;

  if (font->cairo_face)
  {
    // The cairo face's user-data destructor frees ft_face and data.
    cairo_font_face_destroy(font->cairo_face);
    font->cairo_face = NULL;
    font->ft_face = NULL;
    font->data = NULL;
  }
  else if (font->ft_face)
  {
    FT_Done_Face(font->ft_face);
    font->ft_face = NULL;
  }

  free(font->data);
  free(font->widths);
  free(font->cid_to_gid);
  free(font->cid_widths);

  if (font->type3_procs)
  {
    for (int i = 0; i < 256; i ++)
    {
      if (font->type3_procs[i])
      {
        pdf_content_free(font->type3_procs[i]);
        free(font->type3_procs[i]);
      }
    }

    free(font->type3_procs);
  }

  free(font->ref_font_name);
  free(font);
}

//
// 'device_clear_fonts()' - free the font structures
//

void
device_clear_fonts(p2c_device_t *dev)
{
  if (!dev || !dev->fonts)
    return;

  /*
   * cairo_face owns ft_face through Cairo user data.
   * Destroy it before freeing font->data because an
   * FT_Memory_Face depends on that data.
   */

  for (size_t i = 0; i < dev->num_fonts; i++)
    p2c_font_destroy(dev->fonts[i]);

  free(dev->fonts);

  dev->fonts = NULL;
  dev->num_fonts = 0;
}

//
// 'device_destroy()' - frees all allocated resources safely
//

void 					  
device_destroy(p2c_device_t *dev)	
{
  if (!dev)
    return;

  /*
   * Destroy Cairo context first because it may retain
   * a reference to the selected Cairo font face.
   */
  if (dev->cr)
  {
    cairo_destroy(dev->cr);
    dev->cr = NULL;
  }
  
  device_clear_fonts(dev);

  for (size_t i = 0; i < dev->num_text_clip_paths; i ++)
    cairo_path_destroy(dev->text_clip_paths[i]);
  free(dev->text_clip_paths);
  
  if (dev->surface)
  {
    cairo_surface_destroy(dev->surface);
    dev->surface = NULL;
  }

  free(dev);
}

//
// 'device_save_to_png()' - Saves the current rendered surface to a PNG file
//

void 						  // O - Void
device_save_to_png(p2c_device_t *dev, 		// I - Active Rendering context
		   const char *filename)	// I - File path where PNG will be saved
{
  if (g_verbose)
    fprintf(stderr, "DEBUG: Writing surface to PNG: %s\n", filename);

  // Use Cairo's built-in utility to write the image surface to the filesystem
  if (cairo_surface_write_to_png(dev->surface, filename) != CAIRO_STATUS_SUCCESS)
  {
    // Report an error if the surface cannot be written
    fprintf(stderr, "ERROR: Unable to write PNG to '%s'.\n", filename);
  }
}
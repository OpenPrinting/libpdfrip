
// Copyright 2025 Yash Kumar Kasaudhan <vididvidid@gmail.com>
// Copyright 2025-2026 Uddhav Phatak <uddhavphatak@gmail.com>
//
// Licensed under Apache License v2.0.  See the file "LICENSE" for more
// information.
//

#ifndef CAIRO_DEVICE_PRIVATE_H
#define CAIRO_DEVICE_PRIVATE_H

#include "../pdf/parser.h"
#include <cairo/cairo.h>
#include <pdfio.h>
#include <ft2build.h>

typedef struct cairo_device_s p2c_device_t;
typedef struct pdfrip_page_s pdfrip_page_t;
typedef struct operand_s operand_t;
typedef struct p2c_font_s p2c_font_t;
typedef struct shading_s shading_t;

// Placement of a page on an output surface
typedef struct p2c_placement_s
{
  double	xdpi, ydpi;		// Output resolution
  int		rotate;			// Clockwise page rotation (0, 90, 180, or 270)
  double	scale;			// Scaling of the rotated page
  double	x, y;			// Top-left corner of the scaled page, in points
					// from the top-left corner of the output
  unsigned	width, height;		// Output size in pixels
  bool		flip_x, flip_y;		// Mirror the output (duplex back side)
} p2c_placement_t;
	
void device_transform(p2c_device_t *dev, double a, double b, double c, double d, double e, double f);

// --- Device Lifecycle ---
void device_page_size(pdfrip_page_t *page, double *width, double *height);
void device_page_matrix(pdfrip_page_t *page, const p2c_placement_t *place, cairo_matrix_t *matrix);
p2c_device_t *device_create(pdfrip_page_t *page, int dpi);
p2c_device_t *device_create_for_surface(pdfrip_page_t *page, cairo_surface_t *surface, const cairo_matrix_t *matrix);
void device_destroy(p2c_device_t *dev);
void device_save_to_png(p2c_device_t *dev, const char *filename);

// --- Graphice State Management ---
void device_save_state(p2c_device_t *dev);
void device_restore_state(p2c_device_t *dev);
void device_set_line_width(p2c_device_t *dev, double width);
void device_set_line_cap(p2c_device_t *dev, double cap);
void device_set_line_join(p2c_device_t *dev, double join);
void device_set_miter_limit(p2c_device_t *dev, double limit);
void device_set_line_dash(p2c_device_t *dev, const double *dashes, size_t num_dashes, double phase);
void device_set_fill_rgb(p2c_device_t *dev, double r, double g, double b);
void device_set_stroke_rgb(p2c_device_t *dev, double r, double g, double b);
void device_set_graphics_state(p2c_device_t *dev, pdfio_dict_t *res_dict, const char *name);
void device_set_fill_gray(p2c_device_t *dev, double g);
void device_set_stroke_gray(p2c_device_t *dev, double g);
void device_set_fill_cmyk(p2c_device_t *dev, double c, double m, double y, double k);
void device_set_stroke_cmyk(p2c_device_t *dev, double c, double m, double y, double k);
void device_set_fill_colorspace(p2c_device_t *dev, pdfio_dict_t *res_dict, const char *name);
void device_set_stroke_colorspace(p2c_device_t *dev, pdfio_dict_t *res_dict, const char *name);
void device_set_fill_color(p2c_device_t *dev, const double *values, size_t num_values);
void device_set_stroke_color(p2c_device_t *dev, const double *values, size_t num_values);

// --- Path Construction ---
void device_move_to(p2c_device_t *dev, double x, double y);
void device_line_to(p2c_device_t *dev, double x, double y);
void device_curve_to(p2c_device_t *dev, double x1, double y1, double x2, double y2, double x3, double y3);
void device_rectangle(p2c_device_t *dev, double x, double y, double w, double h);
void device_close_path(p2c_device_t *dev);

// --- Path Painting ---
void device_stroke(p2c_device_t *dev);
void device_fill(p2c_device_t *dev);
void device_fill_preserve(p2c_device_t *dev);
void device_fill_even_odd(p2c_device_t *dev);
void device_fill_preserve_even_odd(p2c_device_t *dev);
void device_end_path(p2c_device_t *dev);

// --- Clipping Paths ---
void device_clip(p2c_device_t *dev);
void device_clip_even_odd(p2c_device_t *dev);

// --- Text state ---
void device_begin_text(p2c_device_t *dev);
void device_end_text(p2c_device_t *dev);
void device_set_text_leading(p2c_device_t *dev, double leading);
void device_move_text_cursor(p2c_device_t *dev, double tx, double ty);
void device_next_line(p2c_device_t *dev);
void device_set_text_matrix(p2c_device_t *dev, double a, double b, double c, double d, double e, double f);
void device_set_font(p2c_device_t *dev, p2c_font_t *font, double size);
void device_show_text(p2c_device_t *dev, const unsigned char *str, size_t len);
void device_show_text_kerning(p2c_device_t *dev, operand_t *operands, int num_operands);
void device_set_text_rendering_mode(p2c_device_t *dev, int mode);
void device_set_char_spacing(p2c_device_t *dev, double spacing);
void device_set_word_spacing(p2c_device_t *dev, double spacing);
void device_set_horizontal_scaling(p2c_device_t *dev, double percent);
void device_set_text_rise(p2c_device_t *dev, double rise);
void device_get_current_point(p2c_device_t *dev, double *x, double *y);

// --- Images ---
void device_draw_image(p2c_device_t *dev, cairo_surface_t *image, cairo_surface_t *mask, bool interpolate);
void device_fill_image_mask(p2c_device_t *dev, cairo_surface_t *mask, bool interpolate);

// --- Shadings ---
void device_draw_shading(p2c_device_t *dev, const shading_t *shading);
#endif // CAIRO_DEVICE_PRIVATE_H

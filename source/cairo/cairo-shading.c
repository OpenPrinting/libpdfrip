//
// Licensed under Apache License v2.0.  See the file "LICENSE" for more
// information.
//
// Drawing axial and radial shadings (sh operator).
//

#include "cairo-private.h"
#include "../pdf/pdf-shading-private.h"

//
// 'create_gradient()' - Create the cairo gradient for a shading.
//
// With reverse, the gradient goes from the end to the start of the shading.
//

static cairo_pattern_t *
create_gradient(const shading_t *shading,	// I - Shading
                bool            reverse)	// I - Swap the start and the end?
{
  const double	*p0 = reverse ? shading->end : shading->start,
		*p1 = reverse ? shading->start : shading->end;
  bool		extend0 = shading->extend[reverse ? 1 : 0],
		extend1 = shading->extend[reverse ? 0 : 1];
  size_t	n = shading->num_stops;
  cairo_pattern_t *pattern;

  if (shading->radial)
    pattern = cairo_pattern_create_radial(p0[0], p0[1], p0[2], p1[0], p1[1], p1[2]);
  else
    pattern = cairo_pattern_create_linear(p0[0], p0[1], p1[0], p1[1]);

  // Cairo can only extend both ends or none.  To extend a single end, extend
  // both and make the color beyond the other end transparent.
  cairo_pattern_set_extend(pattern, extend0 || extend1 ? CAIRO_EXTEND_PAD : CAIRO_EXTEND_NONE);

  if (!extend0 && extend1)
    cairo_pattern_add_color_stop_rgba(pattern, 0.0, 0.0, 0.0, 0.0, 0.0);

  for (size_t i = 0; i < n; i ++)
  {
    const shading_stop_t *stop = &shading->stops[reverse ? n - 1 - i : i];

    cairo_pattern_add_color_stop_rgb(pattern, reverse ? 1.0 - stop->offset : stop->offset,
                                     stop->rgb[0] / 255.0, stop->rgb[1] / 255.0,
                                     stop->rgb[2] / 255.0);
  }

  if (extend0 && !extend1)
    cairo_pattern_add_color_stop_rgba(pattern, 1.0, 0.0, 0.0, 0.0, 0.0);

  return pattern;
}

//
// 'device_draw_shading()' - Paint a shading over the current clipping area.
//

void
device_draw_shading(p2c_device_t    *dev,	// I - Active Rendering Context
                    const shading_t *shading)	// I - Shading
{
  cairo_t		*cr = dev->cr;
  cairo_pattern_t	*pattern = create_gradient(shading, false), *under;

  cairo_save(cr);

  if (shading->have_bbox)
  {
    const double *b = shading->bbox;

    cairo_new_path(cr);
    cairo_rectangle(cr, b[0], b[1], b[2] - b[0], b[3] - b[1]);
    cairo_clip(cr);
  }

  if (shading->radial && shading->extend[0] && !shading->extend[1])
  {
    // Where circles overlap, cairo only looks at the last one, which can be
    // one of the transparent circles beyond the end.  The reverse gradient has
    // the first one, so paint it below.
    under = create_gradient(shading, true);

    cairo_push_group(cr);
    cairo_set_source(cr, under);
    cairo_paint(cr);
    cairo_set_source(cr, pattern);
    cairo_paint(cr);
    cairo_pop_group_to_source(cr);

    cairo_pattern_destroy(under);
  }
  else
    cairo_set_source(cr, pattern);

  cairo_paint_with_alpha(cr, dev->gstack[dev->gstack_ptr].fill_alpha);

  cairo_restore(cr);
  cairo_pattern_destroy(pattern);
}

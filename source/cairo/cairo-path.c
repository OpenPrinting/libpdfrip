//
// Copyright 2025 Yash Kumar Kasaudhan <vididvidid@gmail.com>
// Copyright 2025-2026 Uddhav Phatak <uddhavphatak@gmail.com>
//
// Licensed under Apache License v2.0.  See the file "LICENSE" for more
// information.
//

#include "cairo-private.h"
#include <math.h>

// --- Internal Helper Functions ---

//
// '_apply_fill_color()' - Sets the current cairo source to the device's fill color 
// 			   and alpha.
// 			   This ensures the "paint" matches the current PDF graphics 
// 			   state for filling.
//

static void 					  // O - Void
_apply_fill_color(p2c_device_t *dev)		// I - Active Rendering Context
{
  // Target the graphics state at the top of the stack.
  graphics_state_t *gs = &dev->gstack[dev->gstack_ptr];

  // Apply RGB and alpha transparency to the Cairo context.
  cairo_set_source_rgba(dev->cr, gs->fill_rgb[0], gs->fill_rgb[1], gs->fill_rgb[2], gs->fill_alpha);
}

//
// '_apply_stroke_color()' - Sets the current cairo source to the device's stroke color 
// 			     and alpha. 
// 			     Used for drawing lines and outlines.
//

static void 					  // O - Void
_apply_stroke_color(p2c_device_t *dev)		// I - Active Rendering Context
{
  // Target the graphics state at the top of the stack.
  graphics_state_t *gs = &dev->gstack[dev->gstack_ptr];

  // Sets Cairo source to the current stroke color settings.
  cairo_set_source_rgba(dev->cr, gs->stroke_rgb[0], gs->stroke_rgb[1], gs->stroke_rgb[2], gs->stroke_alpha);

  // Line width 0 is the thinnest line that can be drawn, 1 pixel wide
  if (gs->line_width == 0.0)
  {
    cairo_matrix_t m;

    cairo_get_matrix(dev->cr, &m);
    cairo_set_line_width(dev->cr, 1.0 / sqrt(fabs(m.xx * m.yy - m.xy * m.yx)));
  }
}

// --- Path Construction ---

//
// 'device_move_to()' - Starts a new sub-path at the specified (x, y) coordinates.
//

void 						  // O - Void				
device_move_to(p2c_device_t *dev,		// I - Active Rendering Context
	       double x, double y)		// I - X and Y coordinates
{
  if (g_verbose) 
    fprintf(stderr, "DEBUG: Path Move To (%f, %f)\n", x, y);

  // Updates Cairo's current point.
  cairo_move_to(dev->cr, x, y);
}

//
// 'device_line_to()' - Adds a straight line segment from the current point to (x, y).
//

void 						  // O - Void
device_line_to(p2c_device_t *dev, 		// I - Active Rendering Context
	       double x, double y)		// I - X and Y coordinates
{
  if (g_verbose) 
    fprintf(stderr, "DEBUG: Path Line To (%f, %f)\n", x, y);

  // Draws a line in the current path.
  cairo_line_to(dev->cr, x, y);
}

//
// 'device_curve_to()' - Adds a cubic Bézier curve to the current path.
//

void 						  // O - Void
device_curve_to(p2c_device_t *dev, 		// I - Active Rendering Context
		double x1, double y1, 		// I - Control point 1 coordinates
		double x2, double y2, 		// I - Control point 2 coordinates
		double x3, double y3)		// I - End Point coordinates
{
  if (g_verbose) 
    fprintf(stderr, "DEBUG: Path Curve To (%f,%f %f,%f %f,%f)\n", x1, y1, x2, y2, x3, y3);

  // Adds a curve using two control points (x1,y1), (x2,y2) and an endpoint (x3,y3).
  cairo_curve_to(dev->cr, x1, y1, x2, y2, x3, y3);
}

//
// 'device_rectangle()' - Adds a closed rectangle sub-path.
//

void 						  // O - Void
device_rectangle(p2c_device_t *dev, 		// I - Active Rendering Context
		 double x, double y, 		// I - Coordinate of lower left coordinates
		 double w, double h)		// I - Width and Height of Rectangle
{
  if (g_verbose) 
    fprintf(stderr, "DEBUG: Path Rectangle (%f,%f size %f x %f)\n", x, y, w, h);

  // Defines a rectangle at (x,y) with width w and height h.
  cairo_rectangle(dev->cr, x, y, w, h);
}

//
// 'device_close_path()' - Closes the current sub-path by drawing a line back to the start.
//

void 						  // O - Void
device_close_path(p2c_device_t *dev)		// I - Active Rendering Context
{
  if (g_verbose) 
    fprintf(stderr, "DEBUG: Path Close\n");

  // Draw a line back to start
  cairo_close_path(dev->cr);
}

// --- Path Painting ---

//
// 'device_stroke()' - Strokes the current path with the current line 
// 		       settings (S operator).
//

void 						  // O - Void
device_stroke(p2c_device_t *dev)		// I - Active Rendering Context
{
  if (g_verbose) 
    fprintf(stderr, "DEBUG: Paint Stroke\n");

  // Prepare Cairo with the current stroke color and transparency.
  _apply_stroke_color(dev);
  
  // Perform the actual drawing operation.
  cairo_stroke_preserve(dev->cr);
  device_end_path(dev);
}

//
// 'device_fill()' - Fills the current path with the current fill settings (f operator).
//

void 						  // O - Void
device_fill(p2c_device_t *dev)			// I - Active Rendering Context	
{
  if (g_verbose) 
    fprintf(stderr, "DEBUG: Paint Fill\n");

  // Prepare Cairo with the current fill color and transparency.
  _apply_fill_color(dev);

  // Fill the interior of the path.
  cairo_fill_preserve(dev->cr);
  device_end_path(dev);
}

//
// 'device_fill_preserve()' - Fills the path but preserves it for a subsequent 
// 			      operation (e.g., stroking). 
// 			      This is used for operators like 'B' (Fill and Stroke).
//

void 						  // O - Void
device_fill_preserve(p2c_device_t *dev)		// I - Active Rendering Context
{
  if (g_verbose) 
    fprintf(stderr, "DEBUG: Paint Fill Preserve\n");

  // Prepare Cairo with the current fill color and transparency.
  _apply_fill_color(dev);

  // Fill the interior but DO NOT clear the path from Cairo's memory.
  cairo_fill_preserve(dev->cr);
}

//
// 'device_fill_even_odd()' - Fills the interior using the Even-Odd rule (f* operator).
//

void 						  // O - Void
device_fill_even_odd(p2c_device_t *dev)		// I - Active Rendering Context
{
  if (g_verbose) 
    fprintf(stderr, "DEBUG: Paint Fill (Even/Odd Rule)\n");

  // Prepare Cairo with the current fill color and transparency.
  _apply_fill_color(dev);
  
  // Temporarily change the fill rule.
  cairo_set_fill_rule(dev->cr, CAIRO_FILL_RULE_EVEN_ODD);
  cairo_fill_preserve(dev->cr);

  // Reset to the default non-zero winding rule.
  cairo_set_fill_rule(dev->cr, CAIRO_FILL_RULE_WINDING); // Reset to default
  device_end_path(dev);
}

//
// 'device_fill_preserve_even_odd()' - Fills using the Even-Odd rule while 
// 				       preserving the path for a later 
// 				       stroke (B* operator).
//

void 							  // O - Void		
device_fill_preserve_even_odd(p2c_device_t *dev)	// I - Active Rendering Context
{
  if (g_verbose) 
    fprintf(stderr, "DEBUG: Paint Fill Preserve (Even/Odd Rule)\n");

  // Prepare Cairo with the current fill color and transparency.
  _apply_fill_color(dev);

  // Set rule to Even-Odd.
  cairo_set_fill_rule(dev->cr, CAIRO_FILL_RULE_EVEN_ODD);

  // Fill the interior and keep the path geometry.
  cairo_fill_preserve(dev->cr);
 
  // Reset the fill rule to default.
  cairo_set_fill_rule(dev->cr, CAIRO_FILL_RULE_WINDING); 
}

// --- Clipping Paths ---

//
// 'device_clip()' - Clip to the current path with the Non-Zero rule once the
// 		     path ends (W operator).
//

void 						  // O - Void
device_clip(p2c_device_t *dev)			// I - Active Rendering Context
{
  if (g_verbose) 
    fprintf(stderr, "DEBUG: Set Clip Path\n");

  // The path is still needed by the painting operator that follows W, see
  // device_end_path().
  dev->pending_clip = CLIP_WINDING;
}

//
// 'device_clip_even_odd()' - Clip to the current path with the Even-Odd rule
// 			      once the path ends (W* operator).
//

void 						  // O - Void
device_clip_even_odd(p2c_device_t *dev)		// I - Active Rendering Context
{
  if (g_verbose) 
    fprintf(stderr, "DEBUG: Set Clip Path (Even/Odd Rule)\n");

  dev->pending_clip = CLIP_EVEN_ODD;
}

//
// 'device_end_path()' - End the current path, applying a clip requested by W
// 			 or W* (n operator, also used by the painting
// 			 operators).
//

void 						  // O - Void
device_end_path(p2c_device_t *dev)		// I - Active Rendering Context
{
  if (dev->pending_clip != CLIP_NONE)
  {
    if (dev->pending_clip == CLIP_EVEN_ODD)
      cairo_set_fill_rule(dev->cr, CAIRO_FILL_RULE_EVEN_ODD);

    // Intersect the current clipping area with the current path.
    cairo_clip(dev->cr);

    // Reset the fill rule to default.
    cairo_set_fill_rule(dev->cr, CAIRO_FILL_RULE_WINDING);
    dev->pending_clip = CLIP_NONE;
  }

  // Clear the current path to prevent it from being drawn with the next one.
  cairo_new_path(dev->cr);
}

//
// 'device_get_current_point()' - Retrieves the current point from the Cairo path.
//                                Used for 'v' operator.
//

void                              			  // O - Void
device_get_current_point(p2c_device_t *dev, 		// I - Active Rendering Context
                         double *x, double *y) 		// O - Current X and Y
{
  if (cairo_has_current_point(dev->cr))
  {
    cairo_get_current_point(dev->cr, x, y);
  }
  else
  {
    *x = 0.0;
    *y = 0.0;
  }
}

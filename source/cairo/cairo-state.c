//
// Copyright 2025 Yash Kumar Kasaudhan <vididvidid@gmail.com>
// Copyright 2025-2026 Uddhav Phatak <uddhavphatak@gmail.com>
//
// Licensed under Apache License v2.0.  See the file "LICENSE" for more
// information.
//

#include "cairo-private.h"
#include <float.h>
#include <limits.h>

// 
// 'cmyk_to_rgb()' - Converts CMYK color values to RGB.
// 		     PDF uses CMYK for print; Cairo requires RGB for display.
//

static void 						  // O - Void  
cmyk_to_rgb(double c, double m, double y, double k, 	// I - c, m, y, k values 
	          double *r, double *g, double *b)		      // I - pointer to r, g, b values
{
  // Colour conversion formula
  *r = (1.0 - c) * (1.0 - k);
  *g = (1.0 - m) * (1.0 - k);
  *b = (1.0 - y) * (1.0 - k);
}

//
// 'device_transform()' - Modifies the Current Transformation Matrix (CTM)
//                        (corresponding to the 'cm' operator).
//

void                              // O - Void
device_transform(p2c_device_t *dev,    // I - Active Rendering Context
                 double a, double b,   // I - Matrix components
                 double c, double d,
                 double e, double f)
{
  cairo_matrix_t matrix;

  if (g_verbose)
    fprintf(stderr, "DEBUG: Applying Transform Matrix: [%f %f %f %f %f %f]\n", a, b, c, d, e, f);

  // Initialize a cairo matrix with the PDF operands
  cairo_matrix_init(&matrix, a, b, c, d, e, f);

  // Apply the transformation to the current context
  cairo_transform(dev->cr, &matrix);
}

// --- Graphics State Management ---

//
// 'device_save_state()' - Saves the current graphics state by pushing it onto the stack.
//

void 						  // O - Void
device_save_state(p2c_device_t *dev)		// I - Active Rendering Context
{
  // Ensure we don't exceed the maximum stack depth (64)
  if (dev->gstack_ptr < (MAX_GSTATE - 1))
  {
    // Save the internal Cairo context state
    cairo_save(dev->cr);
    // Copy the current custom state structure to the next slot
    memcpy(&dev->gstack[dev->gstack_ptr + 1], &dev->gstack[dev->gstack_ptr], sizeof(graphics_state_t));
    // Move the pointer up
    dev->gstack_ptr++;

    if (g_verbose)
      fprintf(stderr, "DEBUG: Graphics state saved. New stack level: %d\n", dev->gstack_ptr);
  }
  else
  {
    fprintf(stderr, "ERROR: Graphics state stack overflow.\n");
  }
}

//
// 'device_restore_state()' - Restores the previous graphics state (Q operator).
// 			      Pops the top state off the stack.
//

void 						  // O - Void
device_restore_state(p2c_device_t *dev)		// I - Active Rendering Context
{
  // Ensure there is a state to return to
  if (dev->gstack_ptr > 0)
  {
    // Revert the Cairo context to its previous settings
    cairo_restore(dev->cr);
    //Move the pointer down
    dev->gstack_ptr--;
    if (g_verbose)
      fprintf(stderr, "DEBUG: Graphics state restored. New stack level: %d\n", dev->gstack_ptr);
  }
  else
  {
    fprintf(stderr, "ERROR: Graphics state stack underflow.\n");
  }
}

//
// 'device_set_line_width()' - Sets the thickness of lines for stroke 
// 			       operations (corresponding to the 'w' operator).
//

void 						  // O - Void
device_set_line_width(p2c_device_t *dev, 	// I - Active Rendering Context
		      double width)		// I - Thickness of Line
{
  if (g_verbose)
    fprintf(stderr, "DEBUG: Setting line width to: %f\n", width);

  // Update the line width value in nternal graphics state for current stack level.
  dev->gstack[dev->gstack_ptr].line_width = width;

  // Apply the line width directly to the Cairo context so it takes effect immediately.
  cairo_set_line_width(dev->cr, width);
}

//
// 'device_set_line_cap()' - Sets the shape of the ends of open lines
// 			     (corresponding to the 'J' operator).
//
// The line cap, line join, miter limit and dash pattern are kept in the
// Cairo context, cairo_save() and cairo_restore() handle them for q and Q.
//

void 						  // O - Void
device_set_line_cap(p2c_device_t *dev, 		// I - Active Rendering Context
		    double cap)			// I - 0 butt, 1 round, 2 square
{
  if (g_verbose)
    fprintf(stderr, "DEBUG: Setting line cap to: %f\n", cap);

  // Other values are not valid and keep the current cap.
  if (cap == 0.0)
    cairo_set_line_cap(dev->cr, CAIRO_LINE_CAP_BUTT);
  else if (cap == 1.0)
    cairo_set_line_cap(dev->cr, CAIRO_LINE_CAP_ROUND);
  else if (cap == 2.0)
    cairo_set_line_cap(dev->cr, CAIRO_LINE_CAP_SQUARE);
}

//
// 'device_set_line_join()' - Sets the shape of the corners of lines
// 			      (corresponding to the 'j' operator).
//

void 						  // O - Void
device_set_line_join(p2c_device_t *dev, 	// I - Active Rendering Context
		     double join)		// I - 0 miter, 1 round, 2 bevel
{
  if (g_verbose)
    fprintf(stderr, "DEBUG: Setting line join to: %f\n", join);

  // Other values are not valid and keep the current join.
  if (join == 0.0)
    cairo_set_line_join(dev->cr, CAIRO_LINE_JOIN_MITER);
  else if (join == 1.0)
    cairo_set_line_join(dev->cr, CAIRO_LINE_JOIN_ROUND);
  else if (join == 2.0)
    cairo_set_line_join(dev->cr, CAIRO_LINE_JOIN_BEVEL);
}

//
// 'device_set_miter_limit()' - Sets the limit for the length of mitered
// 				corners (corresponding to the 'M' operator).
//

void 						  // O - Void
device_set_miter_limit(p2c_device_t *dev, 	// I - Active Rendering Context
		       double limit)		// I - Miter limit
{
  if (g_verbose)
    fprintf(stderr, "DEBUG: Setting miter limit to: %f\n", limit);

  // Cairo bevels every corner for a limit below 1, the same as for 1.
  // A negative limit keeps the current one.
  if (limit >= 0.0 && limit <= DBL_MAX)
    cairo_set_miter_limit(dev->cr, limit);
}

//
// 'device_set_line_dash()' - Sets the dash pattern of lines
// 			      (corresponding to the 'd' operator).
//

void 						  // O - Void
device_set_line_dash(p2c_device_t *dev, 	// I - Active Rendering Context
		     const double *dashes,	// I - Lengths of dashes and gaps
		     size_t num_dashes,		// I - Number of lengths, 0 for a solid line
		     double phase)		// I - Distance into the pattern to start at
{
  double total = 0.0;

  if (g_verbose)
    fprintf(stderr, "DEBUG: Setting line dash with %zu values, phase %f\n",
		     num_dashes, phase);

  // Cairo stops drawing after a negative length or a pattern of only zeros,
  // so such a pattern (and one that is not finite) keeps the current dash.
  for (size_t i = 0; i < num_dashes; i ++)
  {
    if (!(dashes[i] >= 0.0 && dashes[i] <= DBL_MAX))
      return;

    total += dashes[i];
  }

  if (num_dashes > 0 && !(total > 0.0 && total <= DBL_MAX))
    return;

  if (num_dashes > INT_MAX || !(phase >= -DBL_MAX && phase <= DBL_MAX))
    return;

  cairo_set_dash(dev->cr, dashes, (int)num_dashes, phase);
}

//
// 'set_extgstate_dash()' - Sets the dash pattern from the D entry of an
// 			    Extended Graphics State dictionary.
//

static void 					  // O - Void
set_extgstate_dash(p2c_device_t *dev, 		// I - Active Rendering Context
		   pdfio_array_t *value)	// I - [dash_array phase] or NULL
{
  pdfio_array_t *array;
  double *dashes = NULL;
  size_t num_dashes;

  if (pdfioArrayGetSize(value) != 2 || pdfioArrayGetType(value, 1) != PDFIO_VALTYPE_NUMBER)
    return;

  // The dash array may be an indirect reference.
  if ((array = pdfioArrayGetArray(value, 0)) == NULL &&
      (array = pdfioObjGetArray(pdfioArrayGetObj(value, 0))) == NULL)
    return;

  // An empty dash array selects a solid line.
  if ((num_dashes = pdfioArrayGetSize(array)) > 0)
  {
    if ((dashes = malloc(num_dashes * sizeof(double))) == NULL)
      return;

    for (size_t i = 0; i < num_dashes; i ++)
    {
      if (pdfioArrayGetType(array, i) != PDFIO_VALTYPE_NUMBER)
      {
        free(dashes);
        return;
      }

      dashes[i] = pdfioArrayGetNumber(array, i);
    }
  }

  device_set_line_dash(dev, dashes, num_dashes, pdfioArrayGetNumber(value, 1));
  free(dashes);
}

//
// 'device_set_fill_rgb()' - Sets the RGB color used for fill 
// 			   operations (corresponding to the 'rg' operator).
//

void 							  // O - Void
device_set_fill_rgb(p2c_device_t *dev,			// I - Active Rendering Context 
	            double r, double g, double b)	// I - RGB values
{
  if (g_verbose)
    fprintf(stderr, "DEBUG: Setting fill color to RGB(%f, %f, %f)\n", r, g, b);

  // Target the graphics state at the current level of the stack.
  graphics_state_t *gs = &dev->gstack[dev->gstack_ptr];

  // Update the color components.
  gs->fill_rgb[0] = r;
  gs->fill_rgb[1] = g;
  gs->fill_rgb[2] = b;
  
  // Mark the colorspace as RGB.
  gs->fill_colorspace = CS_DEVICE_RGB;
}

//
// 'device_set_stroke_rgb()' - Sets the RGB color used for stroke (line) 
// 			       operations (corresponding to the 'RG' operator).
//

void 							  // O - Void
device_set_stroke_rgb(p2c_device_t *dev, 		// I - Active Rendering Context
		      double r, double g, double b)	// I - RGB values
{
  if (g_verbose)
    fprintf(stderr, "DEBUG: Setting stroke color to RGB(%f, %f, %f)\n", r, g, b);

  // Target the graphics state at the current level of the stack.
  graphics_state_t *gs = &dev->gstack[dev->gstack_ptr];
  
  // Update the color components.
  gs->stroke_rgb[0] = r;
  gs->stroke_rgb[1] = g;
  gs->stroke_rgb[2] = b;

  // Mark the colorspace as RGB.
  gs->stroke_colorspace = CS_DEVICE_RGB;
}

//
// 'device_set_fill_gray()' - Sets the fill color using a grayscale 
// 			      value (corresponding to the 'g' operator).
//

void 						  // O - Void
device_set_fill_gray(p2c_device_t *dev, 	// I - Active Rendering Context
		     double g)			// I - Grayscale value
{
  if (g_verbose)
    fprintf(stderr, "DEBUG: Setting fill color to Gray(%f)\n", g);

  // Target the graphics state at the current level of the stack.
  graphics_state_t *gs = &dev->gstack[dev->gstack_ptr];
  
  // For grayscale, all RGB components are set to the same value
  gs->fill_rgb[0] = g;
  gs->fill_rgb[1] = g;
  gs->fill_rgb[2] = g;

  // Update colorspace flag
  gs->fill_colorspace = CS_DEVICE_GRAY;
}

//
// 'device_set_stroke_gray()' - Sets the stroke color using a grayscale 
// 				value (corresponding to the 'G' operator).
//

void 						  // O - Void
device_set_stroke_gray(p2c_device_t *dev, 	// I - Active rendering Context
		       double g)		// I - Grayscale value
{
  if (g_verbose)
    fprintf(stderr, "DEBUG: Setting stroke color to Gray(%f)\n", g);

  // Target the graphics state at the current level of the stack.
  graphics_state_t *gs = &dev->gstack[dev->gstack_ptr];
  
  // For grayscale, all RGB components are set to the same value
  gs->stroke_rgb[0] = g;
  gs->stroke_rgb[1] = g;
  gs->stroke_rgb[2] = g;

  // Update colorspace flag
  gs->stroke_colorspace = CS_DEVICE_GRAY;
}

//
// 'device_set_fill_cmyk()' - Sets the fill color using CMYK 
// 			      values (corresponding to the 'k' operator).
//

void 						  // O - Void	
device_set_fill_cmyk(p2c_device_t *dev, 	// I - Active Rendering Context
		     double c, double m, 	// I - c, m y, k values
		     double y, double k)
{
  if (g_verbose)
    fprintf(stderr, "DEBUG: Setting fill color to CMYK(%f, %f, %f, %f)\n", c, m, y, k);

  // Target the graphics state at the current level of the stack.
  graphics_state_t *gs = &dev->gstack[dev->gstack_ptr];

  // Convert CMYK components to RGB for storage
  cmyk_to_rgb(c, m, y, k, &gs->fill_rgb[0], &gs->fill_rgb[1], &gs->fill_rgb[2]);

  // Mark colorspace as CMYK.
  gs->fill_colorspace = CS_DEVICE_CMYK;
}

//
// 'device_set_stroke_cmyk()' - Sets the stroke color using CMYK 
// 				values (corresponding to the 'K' operator)
//

void 						  // O - Void
device_set_stroke_cmyk(p2c_device_t *dev, 	// I - Active Rendering Context
		       double c, double m, 	// I - c, m y, k values
		       double y, double k)
{
  if (g_verbose)
    fprintf(stderr, "DEBUG: Setting stroke color to CMYK(%f, %f, %f, %f)\n", c, m, y, k);

  // Target the graphics state at the current level of the stack.
  graphics_state_t *gs = &dev->gstack[dev->gstack_ptr];
  
  // Convert CMYK components to RGB for storage
  cmyk_to_rgb(c, m, y, k, &gs->stroke_rgb[0], &gs->stroke_rgb[1], &gs->stroke_rgb[2]);

  // Mark colorspace as CMYK.
  gs->stroke_colorspace = CS_DEVICE_CMYK;
}

//
// 'device_set_graphics_state()' - Applies settings from an Extended Graphics State 
// 				   dictionary (corresponding to the 'gs' operator).  
// 				   This is used for advanced parameters like 
// 				   transparency (alpha).
//

void 							  // O - Void
device_set_graphics_state(p2c_device_t *dev, 		// I - Active Rendering Context
			  pdfio_dict_t *res_dict, 	// I - resource dictionary of page
			  const char *name)		// I - Name of GS state to apply
{
  if (g_verbose)
    fprintf(stderr, "DEBUG: Applying graphics state dictionary: /%s\n", name);

  // Retrieve the main dictionary from the page resources object
  if (!res_dict)  
    return;

  // Locate the "ExtGState" sub-dictionary within the resources.
  pdfio_dict_t *extgstate_dict = pdf_dict_get_dict(res_dict, "ExtGState");
  if (!extgstate_dict) 
    return;

  // Look up the specific graphics state dictionary by the provided name.
  pdfio_dict_t *gs_dict = pdf_dict_get_dict(extgstate_dict, name);
  if (!gs_dict) 
    return;

  // Access the current graphics state at the top of the stack.
  graphics_state_t *gs = &dev->gstack[dev->gstack_ptr];

  // Check for Line Width (LW). If present, update the device's line width.
  if (pdfioDictGetType(gs_dict, "LW") == PDFIO_VALTYPE_NUMBER)
    device_set_line_width(dev, pdfioDictGetNumber(gs_dict, "LW"));

  // Check for Line Cap (LC), Line Join (LJ) and Miter Limit (ML).
  if (pdfioDictGetType(gs_dict, "LC") == PDFIO_VALTYPE_NUMBER)
    device_set_line_cap(dev, pdfioDictGetNumber(gs_dict, "LC"));

  if (pdfioDictGetType(gs_dict, "LJ") == PDFIO_VALTYPE_NUMBER)
    device_set_line_join(dev, pdfioDictGetNumber(gs_dict, "LJ"));

  if (pdfioDictGetType(gs_dict, "ML") == PDFIO_VALTYPE_NUMBER)
    device_set_miter_limit(dev, pdfioDictGetNumber(gs_dict, "ML"));

  // Check for Line Dash (D). The value is an array [dash_array phase].
  set_extgstate_dash(dev, pdf_dict_get_array(gs_dict, "D"));

  // Check for Fill Alpha (ca). Sets transparency for fill operations.
  if (pdfioDictGetType(gs_dict, "ca") == PDFIO_VALTYPE_NUMBER)
  {
    gs->fill_alpha = pdfioDictGetNumber(gs_dict, "ca");
    if (g_verbose) fprintf(stderr, "DEBUG: Set fill alpha to %f\n", gs->fill_alpha);
  }

  // Check for Stroke Alpha (CA). Sets transparency for stroke operations.
  if (pdfioDictGetType(gs_dict, "CA") == PDFIO_VALTYPE_NUMBER)
  {
    gs->stroke_alpha = pdfioDictGetNumber(gs_dict, "CA");
    if (g_verbose) fprintf(stderr, "DEBUG: Set stroke alpha to %f\n", gs->stroke_alpha);
  }
}

//
// Licensed under Apache License v2.0.  See the file "LICENSE" for more
// information.
//
// Types used by the shading operator (pdf-shading.c and cairo-shading.c).
//

#ifndef PDF_SHADING_PRIVATE_H
#define PDF_SHADING_PRIVATE_H

#include <stdbool.h>
#include <stddef.h>

typedef struct shading_stop_s
{
  double         offset;       // Position between the start (0) and end (1)
  unsigned char  rgb[3];       // Color
} shading_stop_t;

// Axial or radial shading, in user space
typedef struct shading_s
{
  bool            radial;      // Radial (circles) or axial (line)?
  double          start[3];    // Start point, and radius if radial
  double          end[3];      // End point, and radius if radial
  bool            extend[2];   // Paint before the start/after the end?
  bool            have_bbox;   // Is there a bounding box?
  double          bbox[4];     // Bounding box corners
  shading_stop_t  *stops;      // Colors, sorted by offset
  size_t          num_stops;   // Number of colors
} shading_t;

#endif // PDF_SHADING_PRIVATE_H

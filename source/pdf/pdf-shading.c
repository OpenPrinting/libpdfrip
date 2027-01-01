//
// Licensed under Apache License v2.0.  See the file "LICENSE" for more
// information.
//
// Shadings: read the axial and radial shadings painted by the sh operator
// (PDF 32000-1 8.7.4.5) and evaluate their color functions (7.10).
//

#include "pdfops-private.h"
#include "pdf-image-private.h"
#include "pdf-shading-private.h"
#include <math.h>
#include <string.h>

#define MAX_COMPS 4		// Components of the supported color spaces
#define MAX_FUNCTIONS 1024	// Functions in one shading
#define MAX_FUNCTION_DEPTH 8	// Nesting of stitching functions
#define NUM_COLORS 256		// Colors to sample from a shading
#define MIN_COLORS 16		// Colors to sample from each part of it

// Function with one input value
typedef struct function_s
{
  int            type;			// Function type (0, 2, or 3)
  double         domain[2];		// Range of the input value
  int            ncomps;		// Number of output values
  bool           have_range;		// Limit the output values?
  double         range[2 * MAX_COMPS];	// Limits of the output values

  // Sampled (type 0)
  unsigned char  *samples;		// Sample data
  size_t         num_samples;		// Number of samples
  int            bps;			// Bits per sample value
  double         decode[2 * MAX_COMPS];	// Output range of the sample values

  // Exponential interpolation (type 2)
  double         c0[MAX_COMPS];		// Output values at 0
  double         c1[MAX_COMPS];		// Output values at 1
  double         exponent;		// Interpolation exponent

  // Stitching (type 3)
  struct function_s  **functions;	// Functions to combine
  size_t         num_functions;		// Number of functions
  double         *bounds;		// num_functions - 1 limits between them

  // Input range for the samples (type 0) or for each function (type 3)
  double         *encode;
} function_t;

static double
clamp(double value,
      double low,
      double high)
{
  // Also maps NaN to low
  return value > low ? (value < high ? value : high) : low;
}

//
// 'get_numbers()' - Copy the numbers of an array, returns false if there are
//                   not enough of them or if one is not a finite number.
//

static bool
get_numbers(pdfio_array_t *array,
            double        *values,
            size_t        count)
{
  if (pdfioArrayGetSize(array) < count)
    return false;

  for (size_t i = 0; i < count; i ++)
  {
    if (pdfioArrayGetType(array, i) != PDFIO_VALTYPE_NUMBER)
      return false;

    values[i] = pdfioArrayGetNumber(array, i);

    if (!isfinite(values[i]))
      return false;
  }

  return true;
}

static void
function_free(function_t *f)
{
  if (!f)
    return;

  for (size_t i = 0; i < f->num_functions; i ++)
    function_free(f->functions[i]);

  free(f->functions);
  free(f->samples);
  free(f->bounds);
  free(f->encode);
  free(f);
}

static function_t *function_load(pdfio_dict_t *dict, pdfio_obj_t *obj, int ncomps, int depth, int *count);

//
// 'function_load_item()' - Load a function from an array.
//

static function_t *
function_load_item(pdfio_array_t *array,
                   size_t        index,
                   int           ncomps,
                   int           depth,
                   int           *count)
{
  pdfio_obj_t	*obj = pdfioArrayGetObj(array, index);
  pdfio_dict_t	*dict = obj ? pdfioObjGetDict(obj) : pdfioArrayGetDict(array, index);

  return function_load(dict, obj, ncomps, depth, count);
}

//
// 'load_sampled()' - Load the samples of a type 0 function.
//

static bool
load_sampled(function_t   *f,
             pdfio_dict_t *dict,
             pdfio_obj_t  *obj)
{
  double	size;
  size_t	length;
  pdfio_array_t	*array;

  // There has to be one input value, and the output ranges are required
  if (pdfioArrayGetSize(pdf_dict_get_array(dict, "Size")) != 1 ||
      !get_numbers(pdf_dict_get_array(dict, "Size"), &size, 1) ||
      size < 1.0 || size > 65536.0 || !f->have_range)
    return false;

  f->num_samples = (size_t)size;
  f->bps         = (int)pdfioDictGetNumber(dict, "BitsPerSample");

  if (f->bps != 1 && f->bps != 2 && f->bps != 4 && f->bps != 8 && f->bps != 12 &&
      f->bps != 16 && f->bps != 24 && f->bps != 32)
    return false;

  if ((f->encode = malloc(2 * sizeof(double))) == NULL)
    return false;

  if ((array = pdf_dict_get_array(dict, "Encode")) == NULL)
  {
    f->encode[0] = 0.0;
    f->encode[1] = size - 1.0;
  }
  else if (!get_numbers(array, f->encode, 2))
    return false;

  if ((array = pdf_dict_get_array(dict, "Decode")) == NULL)
    memcpy(f->decode, f->range, sizeof(f->decode));
  else if (!get_numbers(array, f->decode, 2 * (size_t)f->ncomps))
    return false;

  f->samples = pdf_read_stream(obj, true, &length);

  return f->samples &&
         length >= (f->num_samples * (size_t)f->ncomps * (size_t)f->bps + 7) / 8;
}

//
// 'load_stitching()' - Load the functions combined by a type 3 function.
//

static bool
load_stitching(function_t   *f,
               pdfio_dict_t *dict,
               int          depth,
               int          *count)
{
  pdfio_array_t	*functions = pdf_dict_get_array(dict, "Functions");
  size_t	num_functions = pdfioArrayGetSize(functions);

  if (num_functions < 1 || num_functions > MAX_FUNCTIONS)
    return false;

  f->functions = calloc(num_functions, sizeof(*f->functions));
  f->bounds    = calloc(num_functions, sizeof(double));
  f->encode    = calloc(num_functions, 2 * sizeof(double));

  if (!f->functions || !f->bounds || !f->encode ||
      !get_numbers(pdf_dict_get_array(dict, "Bounds"), f->bounds, num_functions - 1) ||
      !get_numbers(pdf_dict_get_array(dict, "Encode"), f->encode, 2 * num_functions))
    return false;

  for (size_t i = 0; i < num_functions; i ++)
  {
    if ((f->functions[i] = function_load_item(functions, i, f->ncomps, depth + 1, count)) == NULL)
      return false;

    f->num_functions ++;
  }

  return true;
}

//
// 'function_load()' - Load a function with one input and ncomps output values.
//
// obj is the function object, or NULL for a direct dictionary. count is the
// number of functions loaded so far, so that functions which refer to
// themselves cannot take forever.
//

static function_t *
function_load(pdfio_dict_t *dict,
              pdfio_obj_t  *obj,
              int          ncomps,
              int          depth,
              int          *count)
{
  function_t	*f;
  pdfio_array_t	*c0, *c1, *range;
  bool		ret;

  if (!dict || depth > MAX_FUNCTION_DEPTH || ++ *count > MAX_FUNCTIONS ||
      (f = calloc(1, sizeof(*f))) == NULL)
    return NULL;

  f->type   = pdfioDictGetType(dict, "FunctionType") == PDFIO_VALTYPE_NUMBER ?
              (int)pdfioDictGetNumber(dict, "FunctionType") : -1;
  f->ncomps = ncomps;

  ret = get_numbers(pdf_dict_get_array(dict, "Domain"), f->domain, 2) &&
        f->domain[0] <= f->domain[1];

  if ((range = pdf_dict_get_array(dict, "Range")) != NULL)
  {
    f->have_range = true;
    ret = ret && get_numbers(range, f->range, 2 * (size_t)ncomps);
  }

  switch (f->type)
  {
    case 0 :
        ret = ret && load_sampled(f, dict, obj);
        break;

    case 2 :
        c0 = pdf_dict_get_array(dict, "C0");
        c1 = pdf_dict_get_array(dict, "C1");
        f->c1[0]    = 1.0;
        f->exponent = pdfioDictGetNumber(dict, "N");

        // The default is one output value, from 0 to 1
        ret = ret && (c0 ? get_numbers(c0, f->c0, (size_t)ncomps) : ncomps == 1) &&
              (c1 ? get_numbers(c1, f->c1, (size_t)ncomps) : ncomps == 1);
        break;

    case 3 :
        ret = ret && load_stitching(f, dict, depth, count);
        break;

    default :
        ret = false;
        break;
  }

  if (!ret)
  {
    function_free(f);
    return NULL;
  }

  return f;
}

//
// 'get_sample()' - Get a sample value of a type 0 function, from 0 to 1.
//

static double
get_sample(const function_t *f,
           size_t           index)
{
  size_t	bit = index * (size_t)f->bps;
  const unsigned char *data = f->samples + bit / 8;
  double	value = 0.0;

  if (f->bps < 8)
    value = (data[0] >> (8 - f->bps - (int)(bit & 7))) & ((1 << f->bps) - 1);
  else if (f->bps == 12)
    value = (bit & 7) ? (data[0] & 15) << 8 | data[1] : data[0] << 4 | data[1] >> 4;
  else
  {
    for (int i = 0; i < f->bps / 8; i ++)
      value = value * 256.0 + data[i];
  }

  return value / (ldexp(1.0, f->bps) - 1.0);
}

static double
interpolate(double x,
            double xmin, double xmax,
            double ymin, double ymax)
{
  return xmax > xmin ? ymin + (x - xmin) * (ymax - ymin) / (xmax - xmin) : ymin;
}

//
// 'function_eval()' - Compute the output values of a function.
//

static void
function_eval(const function_t *f,
              double           x,
              double           *out)
{
  x = clamp(x, f->domain[0], f->domain[1]);

  if (f->type == 0)
  {
    double	pos = clamp(interpolate(x, f->domain[0], f->domain[1], f->encode[0], f->encode[1]),
                            0.0, (double)(f->num_samples - 1));
    size_t	i0 = (size_t)pos,
		i1 = i0 + 1 < f->num_samples ? i0 + 1 : i0;

    for (int c = 0; c < f->ncomps; c ++)
    {
      double	s0 = get_sample(f, i0 * (size_t)f->ncomps + (size_t)c),
		s1 = get_sample(f, i1 * (size_t)f->ncomps + (size_t)c);

      out[c] = interpolate(s0 + (s1 - s0) * (pos - (double)i0), 0.0, 1.0,
                           f->decode[2 * c], f->decode[2 * c + 1]);
    }
  }
  else if (f->type == 2)
  {
    double	power = f->exponent == 1.0 ? x : pow(x, f->exponent);

    for (int c = 0; c < f->ncomps; c ++)
      out[c] = f->c0[c] + power * (f->c1[c] - f->c0[c]);
  }
  else
  {
    size_t	i = 0, last = f->num_functions - 1;

    while (i < last && x >= f->bounds[i])
      i ++;

    x = interpolate(x, i > 0 ? f->bounds[i - 1] : f->domain[0],
                    i < last ? f->bounds[i] : f->domain[1],
                    f->encode[2 * i], f->encode[2 * i + 1]);

    function_eval(f->functions[i], x, out);
  }

  if (f->have_range)
  {
    for (int c = 0; c < f->ncomps; c ++)
      out[c] = clamp(out[c], f->range[2 * c], f->range[2 * c + 1]);
  }
}

static int
compare_doubles(const void *a,
                const void *b)
{
  double da = *(const double *)a, db = *(const double *)b;

  return da < db ? -1 : da > db;
}

//
// 'load_stops()' - Sample the colors of a shading.
//
// The color can change suddenly at the bounds of a stitching function, so each
// part between two bounds is sampled separately.
//

static bool
load_stops(shading_t                *shading,
           const image_colorspace_t *cs,
           function_t               **functions,
           int                      num_functions,
           const double             domain[2])
{
  double	*parts, v[MAX_COMPS];
  size_t	num_parts = 1, max_parts = 2, steps;

  for (int i = 0; i < num_functions; i ++)
    max_parts += functions[i]->num_functions;

  if ((parts = malloc(max_parts * sizeof(double))) == NULL)
    return false;

  parts[0] = domain[0];

  for (int i = 0; i < num_functions; i ++)
  {
    for (size_t j = 0; j + 1 < functions[i]->num_functions; j ++)
    {
      if (functions[i]->bounds[j] > domain[0] && functions[i]->bounds[j] < domain[1])
        parts[num_parts ++] = functions[i]->bounds[j];
    }
  }

  qsort(parts, num_parts, sizeof(double), compare_doubles);
  parts[num_parts] = domain[1];

  steps = NUM_COLORS / num_parts > MIN_COLORS ? NUM_COLORS / num_parts : MIN_COLORS;

  if ((shading->stops = malloc(num_parts * (steps + 1) * sizeof(*shading->stops))) != NULL)
  {
    for (size_t i = 0; i < num_parts; i ++)
    {
      for (size_t j = 0; j <= steps; j ++)
      {
        shading_stop_t	*stop = &shading->stops[shading->num_stops ++];
        double		pos = (double)j / (double)steps,
			width = parts[i + 1] - parts[i];

        stop->offset = interpolate(parts[i] + pos * width, domain[0], domain[1], 0.0, 1.0);

        // Stay inside of this part, the bounds belong to the next one
        pos = parts[i] + clamp(pos, 1e-6, 1.0 - 1e-6) * width;

        if (num_functions == 1)
          function_eval(functions[0], pos, v);
        else
        {
          for (int c = 0; c < num_functions; c ++)
            function_eval(functions[c], pos, v + c);
        }

        for (int c = 0; c < cs->ncomps; c ++)
          v[c] = clamp(v[c], 0.0, 1.0);

        pixel_to_rgb(cs, v, stop->rgb);
      }
    }
  }

  free(parts);

  return shading->stops != NULL;
}

//
// 'pdf_draw_shading()' - Paint a shading (sh) over the current clipping area.
//

void
pdf_draw_shading(p2c_device_t *dev,
                 pdfio_dict_t *resources,
                 const char   *name)
{
  pdfio_dict_t		*dict = pdf_dict_get_dict(pdf_dict_get_dict(resources, "Shading"), name);
  pdfio_array_t		*array;
  image_colorspace_t	cs = { 0 };
  shading_t		shading = { 0 };
  function_t		*functions[MAX_COMPS] = { NULL };
  int			type, num_functions = 1, count = 0;
  double		coords[6], domain[2] = { 0.0, 1.0 };
  bool			ret = true;

  if (!dict)
  {
    fprintf(stderr, "WARNING: Shading '%s' not found.\n", name);
    return;
  }

  type = (int)pdfioDictGetNumber(dict, "ShadingType");

  if (type != 2 && type != 3)
  {
    fprintf(stderr, "WARNING: Shadings of type %d are not supported yet.\n", type);
    return;
  }

  if (!colorspace_from_dict(resources, dict, &cs) || cs.kind == IMAGE_INDEXED)
  {
    fprintf(stderr, "WARNING: Color space of shading '%s' is not supported yet.\n", name);
    goto done;
  }

  // One function for all color components, or an array with one for each
  if ((array = pdf_dict_get_array(dict, "Function")) != NULL)
  {
    num_functions = (int)pdfioArrayGetSize(array);
    ret = num_functions == 1 || num_functions == cs.ncomps;

    for (int i = 0; ret && i < num_functions; i ++)
    {
      functions[i] = function_load_item(array, (size_t)i, num_functions == 1 ? cs.ncomps : 1, 0, &count);
      ret = functions[i] != NULL;
    }
  }
  else
  {
    functions[0] = function_load(pdf_dict_get_dict(dict, "Function"),
                                 pdfioDictGetObj(dict, "Function"), cs.ncomps, 0, &count);
    ret = functions[0] != NULL;
  }

  if (!ret)
  {
    fprintf(stderr, "WARNING: Function of shading '%s' is not valid or not supported yet.\n", name);
    goto done;
  }

  // [x0 y0 x1 y1], or [x0 y0 r0 x1 y1 r1]
  shading.radial = type == 3;

  if (!get_numbers(pdf_dict_get_array(dict, "Coords"), coords, shading.radial ? 6 : 4) ||
      ((array = pdf_dict_get_array(dict, "Domain")) != NULL && !get_numbers(array, domain, 2)) ||
      domain[0] > domain[1] ||
      (shading.radial && (coords[2] < 0.0 || coords[5] < 0.0)))
  {
    fprintf(stderr, "WARNING: Shading '%s' is not valid.\n", name);
    goto done;
  }

  memcpy(shading.start, coords, (shading.radial ? 3 : 2) * sizeof(double));
  memcpy(shading.end, coords + (shading.radial ? 3 : 2), (shading.radial ? 3 : 2) * sizeof(double));

  // Nothing is painted if the start and the end are the same
  if (!memcmp(shading.start, shading.end, sizeof(shading.start)))
    goto done;

  array = pdf_dict_get_array(dict, "Extend");
  shading.extend[0] = pdfioArrayGetBoolean(array, 0);
  shading.extend[1] = pdfioArrayGetBoolean(array, 1);

  shading.have_bbox = get_numbers(pdf_dict_get_array(dict, "BBox"), shading.bbox, 4);

  if (load_stops(&shading, &cs, functions, num_functions, domain))
    device_draw_shading(dev, &shading);

  done:

  for (int i = 0; i < MAX_COMPS; i ++)
    function_free(functions[i]);

  free(shading.stops);
  free(cs.lookup);
}

//
// Raster output tests for libpdfrip.
//
// Copyright 2026 Uddhav Phatak <uddhavphatak@gmail.com>
//
// Licensed under Apache License v2.0.  See the file "LICENSE" for more
// information.
//
// Usage:
//
//   testraster <pdf2cairo executable>
//
// Renders pages to PNG and to CUPS, PWG, and Apple Raster, reads the raster
// files back with libcups, and checks them against the PNG output.
//

#include <cairo.h>
#include <cups/raster.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <sys/stat.h>
#include "test.h"

#define OUTPUT_DIR	"testfiles/renderer-output/raster/"
#define TEXT_PDF	"testfiles/input/text/TextWithShape.pdf"
#define MULTI_PDF	"testfiles/input/full_pdf/test_file_4pg.pdf"
#define MAX_PAGES	8

// One page read from a raster file
typedef struct raster_page_s
{
  cups_page_header2_t	header;		// Page header
  unsigned char		*data;		// cupsHeight lines of cupsBytesPerLine bytes
} raster_page_t;

static char	renderer[1024];		// Quoted pdf2cairo command


//
// 'test_end()' - End a test with a message, recording failures.
//
// test_end() does not clear testsPassed for failed tests.
//

static void
test_end(bool       pass,		// I - `true` if the test passed
         const char *message, ...)	// I - printf-style message
{
  char		buffer[1024];		// Formatted message
  va_list	ap;			// Pointer to arguments


  va_start(ap, message);
  vsnprintf(buffer, sizeof(buffer), message, ap);
  va_end(ap);

  if (!pass)
    testsPassed = false;

  testEndMessage(pass, "%s", buffer);
}

//
// 'apple_page_count()' - Get the page count from an Apple Raster file header.
//
// libcups reads past the page count without returning it.
//

static unsigned				  // O - Page count or 0 on error
apple_page_count(const char *filename)	// I - Apple Raster file
{
  unsigned char	header[12];		// "UNIRAST\0" and the page count
  int		fd = open(filename, O_RDONLY);
  bool		ok = fd >= 0 && read(fd, header, sizeof(header)) == (ssize_t)sizeof(header) && !memcmp(header, "UNIRAST", 8);


  if (fd >= 0)
    close(fd);

  return (ok ? ((unsigned)header[8] << 24) | ((unsigned)header[9] << 16) | ((unsigned)header[10] << 8) | header[11] : 0);
}


//
// 'run()' - Run pdf2cairo with arguments, returning its exit status.
//

static int				  // O - Exit status
run(const char *args, ...)		// I - printf-style arguments
{
  char		command[2048];		// Command line
  int		len;			// Length of the command
  va_list	ap;			// Pointer to arguments


  len = snprintf(command, sizeof(command), "%s ", renderer);

  va_start(ap, args);
  vsnprintf(command + len, sizeof(command) - (size_t)len, args, ap);
  va_end(ap);

  return (system(command));
}

//
// 'read_raster()' - Read the pages of a CUPS, PWG, or Apple Raster file.
//

static size_t				  // O - Number of pages read
read_raster(const char    *filename,	// I - Raster file
            raster_page_t *pages)	// O - Pages (MAX_PAGES)
{
  int		fd;			// Raster file
  cups_raster_t	*ras;			// Raster stream
  size_t	num_pages = 0;		// Number of pages read


  if ((fd = open(filename, O_RDONLY)) < 0)
  {
    testError("Unable to open '%s': %s", filename, strerror(errno));
    return (0);
  }

  if ((ras = cupsRasterOpen(fd, CUPS_RASTER_READ)) == NULL)
  {
    testError("Unable to read '%s': %s", filename, cupsRasterErrorString());
    close(fd);
    return (0);
  }

  while (num_pages < MAX_PAGES && cupsRasterReadHeader2(ras, &pages[num_pages].header))
  {
    raster_page_t	*page = pages + num_pages;
    unsigned		bpl = page->header.cupsBytesPerLine,
			y;		// Current line

    if ((page->data = malloc((size_t)bpl * page->header.cupsHeight)) == NULL)
      break;

    for (y = 0; y < page->header.cupsHeight; y ++)
    {
      if (cupsRasterReadPixels(ras, page->data + (size_t)y * bpl, bpl) != bpl)
        break;
    }

    if (y < page->header.cupsHeight)
    {
      testError("Page %u of '%s' is truncated.", (unsigned)num_pages + 1, filename);
      free(page->data);
      break;
    }

    num_pages ++;
  }

  cupsRasterClose(ras);
  close(fd);

  return (num_pages);
}

//
// 'free_raster()' - Free the pages read from a raster file.
//

static void
free_raster(raster_page_t *pages,	// I - Pages
            size_t        num_pages)	// I - Number of pages
{
  for (size_t i = 0; i < num_pages; i ++)
    free(pages[i].data);
}

//
// 'read_png()' - Load a PNG file written by pdf2cairo.
//

static cairo_surface_t *		  // O - Image or NULL
read_png(const char *filename)		// I - PNG file
{
  cairo_surface_t *png = cairo_image_surface_create_from_png(filename);

  if (cairo_surface_status(png) != CAIRO_STATUS_SUCCESS)
  {
    testError("Unable to read '%s': %s", filename, cairo_status_to_string(cairo_surface_status(png)));
    cairo_surface_destroy(png);
    return (NULL);
  }

  cairo_surface_flush(png);

  return (png);
}

//
// 'png_pixel()' - Get a pixel of a PNG image as 0xRRGGBB.
//

static uint32_t				  // O - Pixel
png_pixel(cairo_surface_t *png,		// I - Image
          unsigned        x,		// I - Column
          unsigned        y)		// I - Row
{
  const unsigned char *row = cairo_image_surface_get_data(png) + (size_t)y * (size_t)cairo_image_surface_get_stride(png);

  return (((const uint32_t *)row)[x] & 0xffffff);
}

//
// 'gray_of()' - Get the gray value pdf2cairo writes for a pixel.
//

static unsigned				  // O - Gray value
gray_of(uint32_t pixel)			// I - 0xRRGGBB pixel
{
  return ((31 * ((pixel >> 16) & 255) + 61 * ((pixel >> 8) & 255) + 8 * (pixel & 255) + 50) / 100);
}

//
// 'raster_value()' - Get a pixel of a raster page as 0xRRGGBB, gray, or bit.
//

static uint32_t				  // O - Pixel value
raster_value(const raster_page_t *page,	// I - Page
             unsigned            x,	// I - Column
             unsigned            y)	// I - Row
{
  const unsigned char *line = page->data + (size_t)y * page->header.cupsBytesPerLine;

  switch (page->header.cupsBitsPerPixel)
  {
    case 1 :
        return ((line[x / 8] >> (7 - (x & 7))) & 1);
    case 8 :
        return (line[x]);
    default :
        line += 3 * x;
        return (((uint32_t)line[0] << 16) | ((uint32_t)line[1] << 8) | line[2]);
  }
}

//
// 'compare_png()' - Count the pixels of a raster page that differ from what
//                   the PNG output gives for its color space.
//

static size_t				  // O - Number of differing pixels
compare_png(const raster_page_t *page,	// I - Raster page
            cairo_surface_t     *png)	// I - PNG of the same page
{
  unsigned	width = (unsigned)cairo_image_surface_get_width(png),
		height = (unsigned)cairo_image_surface_get_height(png);
  size_t	differ = 0;		// Number of differing pixels


  // Page sizes are rounded to PWG media sizes, so the raster page can be a
  // pixel larger or smaller than the PNG
  if (width > page->header.cupsWidth)
    width = page->header.cupsWidth;
  if (height > page->header.cupsHeight)
    height = page->header.cupsHeight;

  for (unsigned y = 0; y < height; y ++)
  {
    for (unsigned x = 0; x < width; x ++)
    {
      uint32_t pixel = png_pixel(png, x, y),
	       value = raster_value(page, x, y);

      switch (page->header.cupsBitsPerPixel)
      {
        case 1 :			// Only pure white and black are certain
            if ((pixel == 0xffffff && value) || (pixel == 0 && !value))
              differ ++;
            break;
        case 8 :
            if (value != gray_of(pixel))
              differ ++;
            break;
        default :
            if (value != pixel)
              differ ++;
            break;
      }
    }
  }

  return (differ);
}

//
// 'test_format()' - Check one raster format and type against the PNG output.
//

static void
test_format(const char      *mime_type,	// I - Output format
            const char      *type,	// I - Raster type
            const char      *filename,	// I - Output filename
            cups_cspace_t   cspace,	// I - Expected color space
            unsigned        bits,	// I - Expected bits per pixel
            cairo_surface_t *png)	// I - PNG of the page
{
  raster_page_t	pages[MAX_PAGES];	// Pages read back
  size_t	num_pages,		// Number of pages
		differ;			// Number of differing pixels
  unsigned	total_pages;		// TotalPageCount of the job
  char		path[1024];		// Output path


  testBegin("%s %s matches the PNG output", mime_type, type);

  snprintf(path, sizeof(path), OUTPUT_DIR "%s", filename);

  if (run("-m %s --type %s -r 100 -o %s " TEXT_PDF " 2>/dev/null", mime_type, type, path))
  {
    test_end(false, "pdf2cairo failed");
    return;
  }

  if ((num_pages = read_raster(path, pages)) != 1)
  {
    test_end(false, "read %u pages, expected 1", (unsigned)num_pages);
    free_raster(pages, num_pages);
    return;
  }

  if (!strcmp(mime_type, "image/urf"))
    total_pages = apple_page_count(path);
  else
    total_pages = pages[0].header.cupsInteger[CUPS_RASTER_PWG_TotalPageCount];

  if (pages[0].header.cupsColorSpace != cspace || pages[0].header.cupsBitsPerPixel != bits ||
      pages[0].header.HWResolution[0] != 100 || pages[0].header.HWResolution[1] != 100 ||
      total_pages != 1)
  {
    test_end(false, "header has color space %d, %u bits, %ux%u dpi, %u total pages", pages[0].header.cupsColorSpace, pages[0].header.cupsBitsPerPixel, pages[0].header.HWResolution[0], pages[0].header.HWResolution[1], total_pages);
  }
  else if ((differ = compare_png(pages, png)) > 0)
  {
    test_end(false, "%u pixels differ", (unsigned)differ);
  }
  else
  {
    test_end(true, "%ux%u", pages[0].header.cupsWidth, pages[0].header.cupsHeight);
  }

  free_raster(pages, num_pages);
}

//
// 'test_duplex()' - Check that back sides are mirrored for the printer.
//

static void
test_duplex(void)
{
  raster_page_t	simplex[MAX_PAGES],	// One-sided pages
		duplex[MAX_PAGES];	// Two-sided pages, back sides rotated
  size_t	num_simplex, num_duplex;// Number of pages
  bool		pass = true;		// Test result


  testBegin("Duplex back sides are rotated for sheet-back=rotated");

  if (run("-m image/pwg-raster --type sgray_8 -r 50 -o " OUTPUT_DIR "simplex.pwg " MULTI_PDF " 2>/dev/null") ||
      run("-m image/pwg-raster --type sgray_8 -r 50 --sides two-sided-long-edge --sheet-back rotated -o " OUTPUT_DIR "duplex.pwg " MULTI_PDF " 2>/dev/null"))
  {
    test_end(false, "pdf2cairo failed");
    return;
  }

  num_simplex = read_raster(OUTPUT_DIR "simplex.pwg", simplex);
  num_duplex  = read_raster(OUTPUT_DIR "duplex.pwg", duplex);

  if (num_simplex != 4 || num_duplex != 4)
  {
    test_end(false, "read %u and %u pages, expected 4", (unsigned)num_simplex, (unsigned)num_duplex);
    pass = false;
  }

  for (size_t i = 0; pass && i < num_duplex; i ++)
  {
    const cups_page_header2_t *h = &duplex[i].header;
    bool	back = (i & 1) != 0;	// Pages 2 and 4 are back sides
    unsigned	xform = back ? 0xffffffffU : 1,
		width = h->cupsWidth,
		height = h->cupsHeight;
    size_t	differ = 0;		// Pixels differing by more than antialiasing

    if (!h->Duplex || h->cupsInteger[CUPS_RASTER_PWG_CrossFeedTransform] != xform || h->cupsInteger[CUPS_RASTER_PWG_FeedTransform] != xform)
    {
      test_end(false, "page %u has Duplex=%u and transforms %d/%d", (unsigned)i + 1, h->Duplex, (int)h->cupsInteger[CUPS_RASTER_PWG_CrossFeedTransform], (int)h->cupsInteger[CUPS_RASTER_PWG_FeedTransform]);
      pass = false;
      break;
    }

    for (unsigned y = 0; y < height; y ++)
    {
      for (unsigned x = 0; x < width; x ++)
      {
        int a = (int)raster_value(duplex + i, x, y),
	    b = back ? (int)raster_value(simplex + i, width - 1 - x, height - 1 - y) : (int)raster_value(simplex + i, x, y);

        if (abs(a - b) > (back ? 64 : 0))
          differ ++;
      }
    }

    // Glyph and edge antialiasing may differ slightly once rotated
    if (differ > (size_t)width * height / 200)
    {
      test_end(false, "%u pixels of page %u differ", (unsigned)differ, (unsigned)i + 1);
      pass = false;
    }
  }

  if (pass)
    testEnd(true);

  free_raster(simplex, num_simplex);
  free_raster(duplex, num_duplex);
}

//
// 'test_media()' - Check that a landscape page is turned and fit to A4.
//

static void
test_media(void)
{
  raster_page_t	pages[MAX_PAGES];	// Pages read back
  size_t	num_pages;		// Number of pages
  unsigned	margin, ink = 0;	// White margin width, number of non-white pixels
  bool		blank_margin = true;	// Are the side margins white?


  testBegin("Landscape page is turned and fit to --media iso_a4_210x297mm");

  if (run("-m image/pwg-raster --type sgray_8 -r 50 --media iso_a4_210x297mm -o " OUTPUT_DIR "a4.pwg " TEXT_PDF " 2>/dev/null"))
  {
    test_end(false, "pdf2cairo failed");
    return;
  }

  if ((num_pages = read_raster(OUTPUT_DIR "a4.pwg", pages)) != 1)
  {
    test_end(false, "read %u pages, expected 1", (unsigned)num_pages);
    free_raster(pages, num_pages);
    return;
  }

  // The 960x540pt page is turned to portrait and scaled to the 841.89pt A4
  // length, leaving (595.28 - 540 * 841.89 / 960) / 2 = 60.86pt (42 pixels)
  // white on the left and right
  margin = 40;

  for (unsigned y = 0; y < pages[0].header.cupsHeight; y ++)
  {
    for (unsigned x = 0; x < pages[0].header.cupsWidth; x ++)
    {
      if (raster_value(pages, x, y) == 255)
        continue;

      ink ++;

      if (x < margin || x >= pages[0].header.cupsWidth - margin)
        blank_margin = false;
    }
  }

  if (strcmp(pages[0].header.cupsPageSizeName, "iso_a4_210x297mm") || pages[0].header.cupsWidth != 413 || pages[0].header.cupsHeight != 584)
    test_end(false, "page is %s, %ux%u pixels", pages[0].header.cupsPageSizeName, pages[0].header.cupsWidth, pages[0].header.cupsHeight);
  else if (!blank_margin || !ink)
    test_end(false, "%u non-white pixels, side margins %s", ink, blank_margin ? "white" : "not white");
  else
    testEnd(true);

  free_raster(pages, num_pages);
}

//
// 'main()' - Run the raster output tests.
//

int					  // O - Exit status
main(int  argc,				// I - Number of command-line arguments
     char *argv[])			// I - Command-line arguments
{
  cairo_surface_t	*png = NULL;	// PNG output of the text page
  raster_page_t		pages[MAX_PAGES];// Pages read back
  size_t		num_pages;	// Number of pages
  size_t		used = 0;	// Length of the quoted command


  if (argc != 2)
  {
    fprintf(stderr, "Usage: %s <pdf2cairo executable>\n", argv[0]);
    return (1);
  }

  // Quote the renderer for the shell
  renderer[used ++] = '\'';
  for (const char *ch = argv[1]; *ch && used < sizeof(renderer) - 6; ch ++)
  {
    if (*ch == '\'')
    {
      memcpy(renderer + used, "'\\''", 4);
      used += 4;
    }
    else
      renderer[used ++] = *ch;
  }
  renderer[used ++] = '\'';
  renderer[used]    = '\0';

  mkdir("testfiles/renderer-output", 0777);
  mkdir(OUTPUT_DIR, 0777);

  testBegin("Render the PNG reference");
  if (run("-r 100 -o " OUTPUT_DIR "text.png " TEXT_PDF " 2>/dev/null") || (png = read_png(OUTPUT_DIR "text.png")) == NULL)
  {
    testEnd(false);
    return (1);
  }
  test_end(true, "%dx%d", cairo_image_surface_get_width(png), cairo_image_surface_get_height(png));

  test_format("image/pwg-raster", "srgb_8", "text-srgb.pwg", CUPS_CSPACE_SRGB, 24, png);
  test_format("image/pwg-raster", "sgray_8", "text-sgray.pwg", CUPS_CSPACE_SW, 8, png);
  test_format("image/pwg-raster", "black_1", "text-black.pwg", CUPS_CSPACE_K, 1, png);
  test_format("image/urf", "srgb_8", "text-srgb.urf", CUPS_CSPACE_SRGB, 24, png);
  test_format("image/urf", "sgray_8", "text-sgray.urf", CUPS_CSPACE_SW, 8, png);
  test_format("application/vnd.cups-raster", "srgb_8", "text-srgb.ras", CUPS_CSPACE_SRGB, 24, png);
  test_format("application/vnd.cups-raster", "black_1", "text-black.ras", CUPS_CSPACE_K, 1, png);

  cairo_surface_destroy(png);

  testBegin("Apple Raster job has every page and the page count");
  if (run("-m image/urf --type sgray_8 -r 50 -o " OUTPUT_DIR "multi.urf " MULTI_PDF " 2>/dev/null"))
  {
    test_end(false, "pdf2cairo failed");
  }
  else
  {
    unsigned total_pages = apple_page_count(OUTPUT_DIR "multi.urf");

    num_pages = read_raster(OUTPUT_DIR "multi.urf", pages);
    test_end(num_pages == 4 && total_pages == 4, "%u pages, page count %u", (unsigned)num_pages, total_pages);
    free_raster(pages, num_pages);
  }

  test_duplex();
  test_media();

  testBegin("Raster on standard output with -v matches the file output");
  if (run("-v -m image/pwg-raster --type sgray_8 -r 50 -o - " MULTI_PDF " >" OUTPUT_DIR "stdout.pwg 2>/dev/null") ||
      system("cmp -s " OUTPUT_DIR "stdout.pwg " OUTPUT_DIR "simplex.pwg"))
    testEnd(false);
  else
    testEnd(true);

  testBegin("Unsupported options are rejected without touching the output");
  {
    FILE	*fp;			// Existing output file
    char	contents[16] = "";	// Contents after the runs

    if ((fp = fopen(OUTPUT_DIR "rejected.pwg", "w")) != NULL)
    {
      fputs("keep", fp);
      fclose(fp);
    }

    if (!run("-m image/urf --type black_1 -o " OUTPUT_DIR "rejected.pwg " TEXT_PDF " 2>/dev/null") ||
        !run("-m image/pwg-raster --media no-such-size -o " OUTPUT_DIR "rejected.pwg " TEXT_PDF " 2>/dev/null") ||
        !run("-m image/pwg-raster --sheet-back sideways --sides two-sided-long-edge -o " OUTPUT_DIR "rejected.pwg " TEXT_PDF " 2>/dev/null") ||
        !run("-r 600x300 -o " OUTPUT_DIR "rejected.png " TEXT_PDF " 2>/dev/null") ||
        !run("--type sgray_8 -o " OUTPUT_DIR "rejected.png " TEXT_PDF " 2>/dev/null"))
    {
      test_end(false, "pdf2cairo accepted bad options");
    }
    else
    {
      if ((fp = fopen(OUTPUT_DIR "rejected.pwg", "r")) != NULL)
      {
        if (!fgets(contents, sizeof(contents), fp))
          contents[0] = '\0';
        fclose(fp);
      }

      test_end(!strcmp(contents, "keep"), "existing output %s", strcmp(contents, "keep") ? "was changed" : "kept");
    }
  }

  return (testsPassed ? 0 : 1);
}

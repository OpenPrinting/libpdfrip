//                                                                                         
// Copyright 2025 Yash Kumar Kasaudhan <vididvidid@gmail.com>                              
// Copyright 2025-2026 Uddhav Phatak <uddhavphatak@gmail.com>                                   
//                                                                                         
// Licensed under Apache License v2.0.  See the file "LICENSE" for more                    
// information.                                                                            
//             

#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "pdfops-private.h"
#include "../pdf/parser.h"
#include "../cairo/cairo-private.h"
#include "../raster/raster-private.h"

int g_verbose = 0;

// Long options for raster output
enum
{
  OPT_MEDIA = 256,
  OPT_PRINT_SCALING,
  OPT_SHEET_BACK,
  OPT_SIDES,
  OPT_TYPE
};

static const struct option long_options[] =
{
  { "media",         required_argument, NULL, OPT_MEDIA },
  { "print-scaling", required_argument, NULL, OPT_PRINT_SCALING },
  { "sheet-back",    required_argument, NULL, OPT_SHEET_BACK },
  { "sides",         required_argument, NULL, OPT_SIDES },
  { "type",          required_argument, NULL, OPT_TYPE },
  { NULL,            0,                 NULL, 0 }
};

//
// 'print_usage()' - Function to show command-line help.
//

static void
print_usage(const char *prog_name) // I - Program name
{
  fprintf(stderr, "Usage: %s [options] input.pdf\n", prog_name);
  fprintf(stderr, "\nOptions:\n");
  fprintf(stderr, "  --help                 Display this help message and exit.\n");
  fprintf(stderr, "  -m <mime/type>         Output format: image/png (default), image/pwg-raster,\n");
  fprintf(stderr, "                         image/urf (Apple Raster), or application/vnd.cups-raster.\n");
  fprintf(stderr, "  -o <output>            Specify the output filename (render mode).\n");
  fprintf(stderr, "                         A multi-page PDF writes one PNG per page:\n");
  fprintf(stderr, "                         output-1.png, output-2.png, ...\n");
  fprintf(stderr, "                         Raster formats write every page to one file,\n");
  fprintf(stderr, "                         '-' writes it to the standard output.\n");
  fprintf(stderr, "  -p <pagenum>           Render only this page, to the exact output filename\n");
  fprintf(stderr, "                         (default: every page).\n");
  fprintf(stderr, "  -r <dpi>[x<dpi>]       Specify the resolution in DPI (default: 72), e.g. 300 or\n");
  fprintf(stderr, "                         600x300 (different X and Y values need a raster format).\n");
  fprintf(stderr, "  -t                     Generate an output filename from the input name (e.g., 'input.png').\n");
  fprintf(stderr, "                         Must be used with the -d option.\n");
  fprintf(stderr, "  -d <directory>         Specify the output directory when using -t.\n");
  fprintf(stderr, "  -T                     Generate a temporary filename in 'testfiles/renderer-output/'.\n");
  fprintf(stderr, "  -v                     Enable verbose debugging output.\n"); 
  fprintf(stderr, "\nRaster options:\n");
  fprintf(stderr, "  --type <type>          Color space and bit depth: srgb_8 (default), sgray_8,\n");
  fprintf(stderr, "                         or black_1 (not with Apple Raster).\n");
  fprintf(stderr, "  --media <size>         Media size, e.g. iso_a4_210x297mm, na_letter_8.5x11in,\n");
  fprintf(stderr, "                         A4, or Letter (default: the size of each page).\n");
  fprintf(stderr, "  --print-scaling <mode> Scaling of pages to the media: auto (default),\n");
  fprintf(stderr, "                         auto-fit, fit, fill, or none.\n");
  fprintf(stderr, "  --sides <sides>        one-sided (default), two-sided-long-edge, or\n");
  fprintf(stderr, "                         two-sided-short-edge.\n");
  fprintf(stderr, "  --sheet-back <xform>   Back side transform of the printer\n");
  fprintf(stderr, "                         (pwg-raster-document-sheet-back): normal (default),\n");
  fprintf(stderr, "                         flipped, rotated, or manual-tumble.\n");
}

//
// 'page_filename()' - Name the PNG of one page of a multi-page render.
//

static void
page_filename(char       *buffer,	// O - Page filename
              size_t     bufsize,	// I - Size of buffer
              const char *filename,	// I - Output filename
              size_t     page,		// I - Page number (1-based)
              size_t     num_pages)	// I - Number of pages
{
  const char	*base = strrchr(filename, '/');
  const char	*ext;
  int		width = snprintf(NULL, 0, "%zu", num_pages);

  base = base ? base + 1 : filename;

  // Insert the page number before the extension, if there is one
  if ((ext = strrchr(base, '.')) == NULL || ext == base)
    ext = filename + strlen(filename);

  snprintf(buffer, bufsize, "%.*s-%0*zu%s", (int)(ext - filename), filename,
           width, page, ext);
}

//
// 'write_raster()' - Render pages to one CUPS, PWG, or Apple Raster file.
//

static int				  // O - Exit status
write_raster(
    pdfrip_doc_t                  *doc,	// I - PDF document
    size_t                        first_page,
					// I - First page (0-based)
    size_t                        last_page,
					// I - Last page (0-based)
    const char                    *filename,
					// I - Output filename or "-" for stdout
    const pdfrip_raster_options_t *options)
					// I - Raster options
{
  pdfrip_raster_t	*ras;		// Raster job
  pdfrip_page_t		*page;		// Current page
  struct stat		info;		// Output file information
  bool			ok,		// Status
			regular;	// Is the output a regular file?
  int			fd;		// Output file


  // Check the options before creating or truncating the output file
  if (!raster_check_options(options))
    return (1);

  if (!strcmp(filename, "-"))
  {
    fd = 1;
  }
  else if ((fd = open(filename, O_WRONLY | O_CREAT | O_TRUNC, 0666)) < 0)
  {
    fprintf(stderr, "ERROR: Unable to create '%s': %s\n", filename, strerror(errno));
    return (1);
  }

  regular = fd != 1 && !fstat(fd, &info) && S_ISREG(info.st_mode);

  ok = (ras = raster_start_job(fd, options, (unsigned)(last_page - first_page + 1))) != NULL;

  for (size_t cur_page = first_page; ok && cur_page <= last_page; cur_page ++)
  {
    if ((page = getPageData(doc, cur_page)) == NULL)
      fprintf(stderr, "ERROR: Unable to load page %zu.\n", cur_page + 1);

    ok = page && raster_write_page(ras, page);

    freePageData(page);
  }

  if (ras && !raster_end_job(ras))
    ok = false;

  if (fd != 1)
  {
    if (close(fd) && ok)
    {
      fprintf(stderr, "ERROR: Unable to write '%s': %s\n", filename, strerror(errno));
      ok = false;
    }

    // Don't leave a partial job behind that could be sent to a printer, but
    // never remove devices or pipes
    if (!ok && regular)
      unlink(filename);
  }

  return (ok ? 0 : 1);
}

//
// 'main()' - Main entry for the pdf2cairo
//

int            		  // O - Exit status
main(int argc, 		// I - Number of command-line args
     char **argv) 	// I - Command-line arguments
{
  pdfrip_doc_t 		*PDF_doc;		// PDF meta data structure
						
  // Command-line options
  char 			*input_filename = NULL;		// input PDF filename	
  char 			*output_filename = NULL; 	// output filename
  char			page_output[1100];		// output filename of one page
  int 			pagenum = 0;			// page to render, 0 = all
  size_t 		cur_page,			// page iterator
			first_page, last_page;		// pages to render (0-based)
  int 			xdpi = 72, ydpi = 72;		// resolution
  pdfrip_format_t	format = PDFRIP_FORMAT_PNG;	// output format
  pdfrip_raster_options_t raster_options = { 0 };	// raster output options
  int			status = 0;			// exit status
  int analyze_mode = 0;
  int opt;
 
  // flags
  char *output_dir = NULL;
  int t_flag = 0;
  int T_flag = 0;
  char temp_output_filename[1024]; // Buffer for generated filename


  for (int i = 1; i < argc; i++)
  {
    if (!strcmp(argv[i], "--help"))
    {
      print_usage(argv[0]);
      return (0);
    }
    else if (!strcmp(argv[i], "--analyze"))
    {
      analyze_mode = 1;
      // Shift remaining arguments down
      for (int j = i; j < argc - 1; j++)
      {
        argv[j] = argv[j + 1];
      }
      argc--;
      break;
    }
  }
  while ((opt = getopt_long(argc, argv, "m:o:p:r:d:tTv", long_options, NULL)) != -1)
  {
    switch (opt)
    {
    case 'm':
      if (!raster_get_format(optarg, &format))
      {
        fprintf(stderr, "ERROR: Unsupported output format '%s'.\n", optarg);
        print_usage(argv[0]);
        return (1);
      }
      break;
    case 'o':
      output_filename = optarg;
      break;
    case 'p':
      pagenum = atoi(optarg);
      if (pagenum < 1)
      {
        fprintf(stderr, "ERROR: Invalid page number '%s'.\n", optarg);
        print_usage(argv[0]);
        return (1);
      }
      break;
    case 'r':
      // "300" or "600x300"
      switch (sscanf(optarg, "%dx%d", &xdpi, &ydpi))
      {
        case 1 :
            ydpi = xdpi;
            break;
        case 2 :
            break;
        default :
            xdpi = 0;
            break;
      }

      if (xdpi <= 0 || ydpi <= 0)
      {
        fprintf(stderr, "ERROR: Invalid resolution '%s'.\n", optarg);
        print_usage(argv[0]);
        return (1);
      }
      break;
    case 'd':
      output_dir = optarg;
      break;
    case 't':
      t_flag = 1;
      break;
    case 'T':
      T_flag = 1;
      break;
    case 'v': 
      g_verbose = 1;
      break;
    case OPT_MEDIA:
      raster_options.media = optarg;
      break;
    case OPT_PRINT_SCALING:
      raster_options.print_scaling = optarg;
      break;
    case OPT_SHEET_BACK:
      raster_options.sheet_back = optarg;
      break;
    case OPT_SIDES:
      raster_options.sides = optarg;
      break;
    case OPT_TYPE:
      raster_options.type = optarg;
      break;
    default: // '?'
      print_usage(argv[0]);
      return (1);
    }
  }
  // Check for the required input filename
  if (optind < argc)
  {
    input_filename = argv[optind];
  }
  else
  {
    fprintf(stderr, "ERROR: Missing input PDF file.\n");
    print_usage(argv[0]);
    return (1);
  }

  if (format == PDFRIP_FORMAT_PNG)
  {
    if (raster_options.type || raster_options.media || raster_options.print_scaling || raster_options.sides || raster_options.sheet_back)
    {
      fprintf(stderr, "ERROR: Raster options need a raster output format (-m).\n");
      print_usage(argv[0]);
      return (1);
    }

    if (xdpi != ydpi)
    {
      fprintf(stderr, "ERROR: PNG output needs the same horizontal and vertical resolution.\n");
      return (1);
    }

    if (output_filename && !strcmp(output_filename, "-"))
    {
      fprintf(stderr, "ERROR: PNG output cannot be written to the standard output.\n");
      return (1);
    }
  }

  // --- Filename and Argument Validation for Render Mode ---
  if (!analyze_mode)
  {
    int output_options_count = (output_filename != NULL) + t_flag + T_flag;
    if (output_options_count > 1)
    {
      fprintf(stderr, "ERROR: Options -o, -t/-d, and -T are mutually exclusive.\n");
      print_usage(argv[0]);
      return (1);
    }
    if (t_flag)
    {
      if (output_dir == NULL)
      {
        fprintf(stderr, "ERROR: The -t option requires the -d <directory> option.\n");
        print_usage(argv[0]);
        return (1);
      }
      char *basename = strrchr(input_filename, '/');
      basename = (basename == NULL) ? input_filename : basename + 1;
      char *dot = strrchr(basename, '.');
      size_t len = (dot == NULL) ? strlen(basename) : (size_t)(dot - basename);
      char name_without_ext[256];
      strncpy(name_without_ext, basename, len);
      name_without_ext[len] = '\0';
      snprintf(temp_output_filename, sizeof(temp_output_filename), "%s/%s.%s", output_dir, name_without_ext, raster_get_extension(format));
      output_filename = temp_output_filename;
    }
    else if (T_flag)
    {
      const char *fixed_dir = "testfiles/renderer-output";
      char *basename = strrchr(input_filename, '/');
      basename = (basename == NULL) ? input_filename : basename + 1;
      char *dot = strrchr(basename, '.');
      size_t len = (dot == NULL) ? strlen(basename) : (size_t)(dot - basename);
      char name_without_ext[256];
      strncpy(name_without_ext, basename, len);
      name_without_ext[len] = '\0';
      snprintf(temp_output_filename, sizeof(temp_output_filename), "%s/%s.%s", fixed_dir, name_without_ext, raster_get_extension(format));
      output_filename = temp_output_filename;
    }
    if (output_filename == NULL)
    {
      fprintf(stderr, "ERROR: Missing output filename. Use -o, -t/-d, or -T.\n");
      print_usage(argv[0]);
      return (1);
    }
  }

  //pdf FIle processing
  PDF_doc = openPDFfile(input_filename);	
  if (!PDF_doc)
    return (1);

  if ((size_t)pagenum > PDF_doc->num_pages)
  {
    fprintf(stderr, "ERROR: Page %d does not exist, the PDF has %zu page(s).\n",
            pagenum, PDF_doc->num_pages);
    freePDFdoc(PDF_doc);
    return (1);
  }

  first_page = pagenum ? (size_t)pagenum - 1 : 0;
  last_page  = pagenum ? (size_t)pagenum - 1 : PDF_doc->num_pages - 1;

  if (format != PDFRIP_FORMAT_PNG && output_filename)
  {
    // Raster formats write every page to one stream
    raster_options.format = format;
    raster_options.xdpi   = xdpi;
    raster_options.ydpi   = ydpi;

    status = write_raster(PDF_doc, first_page, last_page, output_filename, &raster_options);
  }
  else
  {
    for(cur_page=first_page; cur_page<=last_page ; cur_page++)
    {
      pdfrip_page_t *page = getPageData(PDF_doc, cur_page); 
    
      p2c_device_t *dev = page ? device_create(page, xdpi) : NULL;
      if (dev)
      {
        if (!pdfrip_render_page(dev, page))
        {
          device_destroy(dev);
          freePageData(page);
          freePDFdoc(PDF_doc);
	  return 1;
        }

        // Rendering several pages writes one PNG per page
        if (output_filename && first_page == last_page)
          device_save_to_png(dev, output_filename);
        else if (output_filename)
        {
          page_filename(page_output, sizeof(page_output), output_filename,
                        cur_page + 1, PDF_doc->num_pages);
          device_save_to_png(dev, page_output);
        }

        device_destroy(dev);
      }
      freePageData(page);
    }
  }

  fprintf(stderr, "%s\n", PDF_doc->version);
  freePDFdoc(PDF_doc);

  return (status);
}

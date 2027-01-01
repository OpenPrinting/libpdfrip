//
// Copyright 2025 Yash Kumar Kasaudhan <vididvidid@gmail.com>
// Copyright 2025-2026 Uddhav Phatak <uddhavphatak@gmail.com>
//
// Licensed under Apache License v2.0.  See the file "LICENSE" for more
// information.
//

#ifndef PDFOPS_PRIVATE_H
#define PDFOPS_PRIVATE_H

#include <stdio.h>
#include <stdlib.h>
#include <pdfio.h>
#include "../cairo/cairo-device-private.h"

typedef struct cairo_device_s p2c_device_t;
typedef struct p2c_font_s p2c_font_t;

typedef struct pdfrip_doc_s
{
  pdfio_file_t 	  *pdf;			// PDF file	
  const char	  *version;		// Version of the PDF file
  size_t 	  num_pages,		// Number of Pages in PDF file
		  num_objects;		// Number of Objects in PDF file
  pdfio_dict_t 	  *catalog_dict; 	// Catalog Dictionary of PDF file
} pdfrip_doc_t;

pdfrip_doc_t* getPDFdata(pdfio_file_t *pdf); 		// get all metadata of PDF file
pdfrip_doc_t* openPDFfile(char* filename);		// open PDF file
void 	      freePDFdoc(pdfrip_doc_t *PDF_data);	// free the data structure

typedef struct pdfrip_page_s
{
  pdfrip_doc_t		*parent_doc;		// PDF Document Data
  pdfio_obj_t		*object;		// Page Object
  pdfio_obj_t		*resource_object;	// Page Resource Object
  pdfio_dict_t		*object_dict,		// Page Dictionary
			*resources_dict;	// Page Resources Dictionary 	
  pdfio_rect_t 		mediaBox;		// Visible page area (CropBox clipped to MediaBox)
  int			rotate;			// Clockwise page rotation (0, 90, 180, or 270)
  size_t 		object_number, 		// Object Number
  	 		num_streams;		// Number of Object Streams
  unsigned short 	gen_number;		// Object Generation Number
} pdfrip_page_t;

pdfrip_page_t* getPageData(pdfrip_doc_t *pdf_doc, size_t page_number); // get Page Data from PDF
void freePageData(pdfrip_page_t *page);

// Dictionary helpers that also follow indirect references ("7 0 R")
pdfio_dict_t  *pdf_dict_get_dict(pdfio_dict_t *dict, const char *key);
pdfio_array_t *pdf_dict_get_array(pdfio_dict_t *dict, const char *key);
pdfio_dict_t  *pdf_page_get_resources(pdfio_obj_t *page_obj);
unsigned char *pdf_read_stream(pdfio_obj_t *obj, bool decode, size_t *size);

// Image XObjects
void pdf_draw_image(p2c_device_t *dev, pdfio_obj_t *obj, pdfio_dict_t *resources);
void pdf_draw_inline_image(p2c_device_t *dev, pdfio_dict_t *dict, const unsigned char *data, size_t size, pdfio_dict_t *resources);

// Shadings
void pdf_draw_shading(p2c_device_t *dev, pdfio_dict_t *resources, const char *name);

// Text helper functions
bool getPageFonts(p2c_device_t *dev);
p2c_font_t *pdf_find_font(p2c_device_t *dev, pdfio_dict_t *resources, const char *name);
bool load_encoding(pdfio_dict_t *font_dict, int encoding[256], const char *names[256]);
#endif //PDFOPS_PRIVATE_H

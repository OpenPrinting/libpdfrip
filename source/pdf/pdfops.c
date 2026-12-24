//
// Copyright 2025 Yash Kumar Kasaudhan <vididvidid@gmail.com>
// Copyright 2025-2026 Uddhav Phatak <uddhavphatak@gmail.com>
//
// Licensed under Apache License v2.0.  See the file "LICENSE" for more
// information.
//

#include "pdfops-private.h"

//
// 'getPDFdata()' - get all metadata of PDF file
//

pdfrip_doc_t*				  // O - Data structure with all values of PDF
getPDFdata(pdfio_file_t *pdf)		// I - PDF file in pdfio_file_t
{
  if(pdf == NULL)
  {
    fprintf(stderr, "ERROR: No PDF file\n");
    return NULL;
  }

  pdfrip_doc_t *PDF_data = (pdfrip_doc_t*)malloc(sizeof(pdfrip_doc_t));
  
  PDF_data->pdf 	  = pdf;
  PDF_data->version 	  = pdfioFileGetVersion(pdf);

  PDF_data->num_pages 	  = pdfioFileGetNumPages(pdf);
  if(PDF_data->num_pages == 0)
  {
    fprintf(stderr, "ERROR: PDF file has no pages\n");
    return NULL;
  }

  PDF_data->num_objects   = pdfioFileGetNumObjs(pdf);
  if(PDF_data->num_objects == 0)
  {
    fprintf(stderr, "ERROR: PDF file has no objects\n");
    return NULL;
  }

  PDF_data->catalog_dict  = pdfioFileGetCatalog(pdf);
  if(!PDF_data->num_objects)
  {
    fprintf(stderr, "ERROR: PDF file has no catalog dictionary\n");
    return NULL;
  }

  return PDF_data;
}

//
// 'openPDFfile()' - get all metadata of PDF file from only the path
//

pdfrip_doc_t*				  // O - Data structure with all values of PDF
openPDFfile(char* filename)		// I - PDF filename
{
  pdfio_file_t *pdf = pdfioFileOpen(filename, NULL, NULL, NULL, NULL);
  if(!pdf)
  {
    fprintf(stderr, "ERROR: No PDF file\n");
    return NULL;
  }

  pdfrip_doc_t *PDF_data = getPDFdata(pdf);

  if(!PDF_data)
  {
    fprintf(stderr, "ERROR: No PDF file data\n");
    return NULL;
  }
 
  return PDF_data;
}

//
// 'freePDFdoc()' - free the pdfrip_doc_t data structure 
//

void 					  // O - Void output
freePDFdoc(pdfrip_doc_t *PDF_data)	// I - ripPDF doc
{
  pdfioFileClose(PDF_data->pdf);
  free(PDF_data);
}

//
// 'page_get_inherited()' - Find the page tree node that defines an inheritable
//                          page attribute (/Resources, /MediaBox, /CropBox,
//                          /Rotate).
//

static pdfio_dict_t *			  // O - Page or ancestor dictionary, NULL if none
page_get_inherited(pdfio_dict_t *dict,	// I - Page dictionary
                   const char   *key)	// I - Attribute name
{
  // Limit the depth in case of a /Parent loop
  for (int depth = 0; dict && depth < 64; depth ++)
  {
    if (pdfioDictGetType(dict, key) != PDFIO_VALTYPE_NONE)
      return (dict);

    dict = pdf_dict_get_dict(dict, "Parent");
  }

  return (NULL);
}

//
// 'pdf_page_get_resources()' - Get the Resources of a page, following an
//                              indirect reference and the page tree.
//

pdfio_dict_t *				  // O - Resources dictionary, NULL if none
pdf_page_get_resources(pdfio_obj_t *page_obj)	// I - Page object
{
  pdfio_dict_t	*dict = page_get_inherited(pdfioObjGetDict(page_obj), "Resources");

  return (dict ? pdf_dict_get_dict(dict, "Resources") : NULL);
}

//
// 'page_get_box()' - Get an inheritable page box with its corners in order.
//

static bool				  // O - `true` if found, `false` otherwise
page_get_box(pdfio_dict_t *page_dict,	// I - Page dictionary
             const char   *key,		// I - "MediaBox" or "CropBox"
             pdfio_rect_t *box)		// O - Page box
{
  pdfio_dict_t	*dict = page_get_inherited(page_dict, key);
  pdfio_array_t	*array = dict ? pdf_dict_get_array(dict, key) : NULL;
  double	x1, y1, x2, y2;

  if (!array || pdfioArrayGetSize(array) != 4)
    return (false);

  x1 = pdfioArrayGetNumber(array, 0);
  y1 = pdfioArrayGetNumber(array, 1);
  x2 = pdfioArrayGetNumber(array, 2);
  y2 = pdfioArrayGetNumber(array, 3);

  box->x1 = x1 < x2 ? x1 : x2;
  box->y1 = y1 < y2 ? y1 : y2;
  box->x2 = x1 < x2 ? x2 : x1;
  box->y2 = y1 < y2 ? y2 : y1;

  return (box->x2 > box->x1 && box->y2 > box->y1);
}

//
// 'getPageData()' - get Page data from PDF
//

pdfrip_page_t* 				  // O - Page data structure
getPageData(pdfrip_doc_t *pdf_doc,	// I - PDF file
	    size_t page_number)		// I - Page number ( 0-based index)
{
  pdfrip_page_t *page = (pdfrip_page_t*)calloc(1, sizeof(pdfrip_page_t));
  pdfio_dict_t	*dict;			// Dictionary with an inherited value
  pdfio_rect_t	media, crop;		// MediaBox and CropBox

  if (!page)
    return (NULL);

  page->parent_doc = pdf_doc;
  page->object = pdfioFileGetPage(pdf_doc->pdf, page_number);
  page->object_dict = pdfioObjGetDict(page->object);

  if ((dict = page_get_inherited(page->object_dict, "Resources")) != NULL)
    page->resources_dict = pdf_dict_get_dict(dict, "Resources");

  // The visible page area is the CropBox clipped to the MediaBox, the same
  // area other PDF renderers print
  if (!page_get_box(page->object_dict, "MediaBox", &media))
    media = (pdfio_rect_t){ 0.0, 0.0, 612.0, 792.0 };

  page->mediaBox = media;

  if (page_get_box(page->object_dict, "CropBox", &crop))
  {
    crop.x1 = crop.x1 > media.x1 ? crop.x1 : media.x1;
    crop.y1 = crop.y1 > media.y1 ? crop.y1 : media.y1;
    crop.x2 = crop.x2 < media.x2 ? crop.x2 : media.x2;
    crop.y2 = crop.y2 < media.y2 ? crop.y2 : media.y2;

    if (crop.x2 > crop.x1 && crop.y2 > crop.y1)
      page->mediaBox = crop;
  }

  if ((dict = page_get_inherited(page->object_dict, "Rotate")) != NULL)
  {
    // /Rotate is a multiple of 90 degrees and may be negative
    int rotate = (int)pdfioDictGetNumber(dict, "Rotate") % 360;

    page->rotate = (rotate + 360) % 360 / 90 * 90;
  }

  page->object_number = pdfioObjGetNumber(page->object);
  page->gen_number = pdfioObjGetGeneration(page->object);
  page->num_streams = pdfioPageGetNumStreams(page->object);

  return page;
}

//
// 'pdf_dict_get_dict()' - Get a dictionary value, following an indirect reference.
//
// pdfioDictGetDict() only returns *direct* dictionaries, but values such as
// /FontDescriptor are almost always indirect ("7 0 R").
//

pdfio_dict_t *				  // O - Dictionary or NULL
pdf_dict_get_dict(pdfio_dict_t *dict,	// I - Dictionary
                  const char   *key)	// I - Key
{
  pdfio_dict_t *value = pdfioDictGetDict(dict, key);

  return value ? value : pdfioObjGetDict(pdfioDictGetObj(dict, key));
}

//
// 'pdf_dict_get_array()' - Get an array value, following an indirect reference.
//

pdfio_array_t *				  // O - Array or NULL
pdf_dict_get_array(pdfio_dict_t *dict,	// I - Dictionary
                   const char   *key)	// I - Key
{
  pdfio_array_t *value = pdfioDictGetArray(dict, key);

  return value ? value : pdfioObjGetArray(pdfioDictGetObj(dict, key));
}

//
// 'pdf_read_stream()' - Read a whole stream object into memory.
//
// With decode false the data is returned as stored, e.g. the JPEG data of a
// DCTDecode image (PDFio itself can only decode FlateDecode).
//

unsigned char *				  // O - Data (free with free()) or NULL
pdf_read_stream(pdfio_obj_t *obj,	// I - Stream object
                bool        decode,	// I - Decode the stream filter?
                size_t      *size)	// O - Number of bytes
{
  pdfio_stream_t *st;
  size_t	capacity = 64 * 1024, total = 0;
  unsigned char	*buffer, *temp;
  ssize_t	bytes;

  *size = 0;

  if (!obj || (st = pdfioObjOpenStream(obj, decode)) == NULL)
    return (NULL);

  if ((buffer = malloc(capacity)) == NULL)
  {
    pdfioStreamClose(st);
    return (NULL);
  }

  while ((bytes = pdfioStreamRead(st, buffer + total, capacity - total)) > 0)
  {
    total += (size_t)bytes;

    if (total == capacity)
    {
      if ((temp = realloc(buffer, capacity * 2)) == NULL)
      {
        free(buffer);
        pdfioStreamClose(st);
        return (NULL);
      }

      buffer = temp;
      capacity *= 2;
    }
  }

  pdfioStreamClose(st);

  if (total == 0)
  {
    free(buffer);
    return (NULL);
  }

  *size = total;
  return (buffer);
}

//
// 'freePageData()' - free Page data structure
//

void 
freePageData(pdfrip_page_t *page)
{
  free(page); 
}

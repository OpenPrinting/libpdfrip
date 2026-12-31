# libpdfrip

libpdfrip is a high-performance PDF rendering and analysis tool built on top of **libpdfio** and the **Cairo 2D** graphics library. It renders PDF pages to PNG, or to CUPS, PWG, and Apple Raster for printers and printer drivers, and includes a content stream inspection utility for debugging and development.

## Features

* Render individual PDF pages directly to PNG.
* Render PDF files to PWG Raster and Apple Raster (URF) for driverless
  (IPP Everywhere/AirPrint) printers, and to CUPS Raster for CUPS printer
  driver filters.
* Configurable output resolution (DPI).
* Content stream analysis mode for inspecting PDF operator usage.
* Optional verbose logging for detailed diagnostics.
* Flexible output naming conventions to support automation and testing.

## Dependencies

The following libraries and tools must be installed:

* C compiler (gcc or clang)
* Meson
* Ninja
* pkg-config
* libpdfio (development headers)
* cairo (development headers)
* FreeType (development headers)
* fontconfig (development headers)
* libjpeg (development headers)
* libpng (development headers)
* libcups 2.3 or later (development headers)

### Debian/Ubuntu Installation

```
sudo apt-get install build-essential meson ninja-build pkg-config libpdfio-dev libcairo2-dev libfreetype-dev libfontconfig-dev libjpeg-dev libpng-dev libcups2-dev
```

## Building

```
git clone https://github.com/OpenPrinting/libpdfrip.git
cd libpdfrip
meson setup build
meson compile -C build
```

This builds:

* `build/pdf2cairo` – primary rendering and analysis tool
* `build/testpdf2cairo` – test runner
* `build/testraster` – raster output test runner

## Usage

```
./build/pdf2cairo [options] input.pdf
```

### Options

| Flag        | Argument          | Description                                                        |
| ----------- | ----------------- | ------------------------------------------------------------------ |
| `--analyze` |                   | Analyze PDF content streams instead of rendering output.           |
| `--help`    |                   | Display usage information.                                         |
| `-m`        | `<mime/type>`     | Output format (see below, default: `image/png`).                   |
| `-o`        | `<output>`        | Output filename when rendering, `-` for the standard output (raster formats only). |
| `-p`        | `<pagenum>`       | Render only this page (default: every page).                       |
| `-r`        | `<dpi>[x<dpi>]`   | Output resolution in DPI (default: 72), e.g. `300`; raster formats also accept `600x300`. |
| `-t`        |                   | Generate a temporary output filename (requires `-d`).              |
| `-d`        | `<directory>`     | Output directory when using `-t`.                                  |
| `-T`        |                   | Generate a temporary filename inside `testfiles/renderer-output/`. |
| `-v`        |                   | Enable verbose diagnostic output.                                  |

Every page is rendered to its own PNG. For a multi-page PDF the page number
is added to the output filename: `-o output.png` writes `output-1.png`,
`output-2.png`, and so on (zero-padded, e.g. `output-01.png`, when there are
10 or more pages). A single-page PDF, or a single page selected with `-p`, is
written to the output filename unchanged.

### Output Formats

| `-m` value                    | Format                         | Used by                                  |
| ----------------------------- | ------------------------------ | ---------------------------------------- |
| `image/png`                   | PNG, one file per page         | Viewing and testing                      |
| `image/pwg-raster`            | PWG Raster (`.pwg`)            | IPP Everywhere printers                  |
| `image/urf`                   | Apple Raster (`.urf`)          | AirPrint printers                        |
| `application/vnd.cups-raster` | CUPS Raster version 3 (`.ras`) | CUPS printer driver filters              |

The raster formats write every page to one file (or the standard output with
`-o -`), and accept these options:

| Option            | Argument   | Description                                                              |
| ----------------- | ---------- | ------------------------------------------------------------------------ |
| `--type`          | `<type>`   | Color space and bit depth: `srgb_8` (default), `sgray_8`, or `black_1` (not Apple Raster). |
| `--media`         | `<size>`   | Media size, e.g. `iso_a4_210x297mm`, `na_letter_8.5x11in`, `A4`, or `Letter` (default: the size of each page). |
| `--print-scaling` | `<mode>`   | Scaling of pages to the media: `auto` (default, shrink pages larger than the media), `auto-fit`, `fit`, `fill`, or `none`. |
| `--sides`         | `<sides>`  | `one-sided` (default), `two-sided-long-edge`, or `two-sided-short-edge`. |
| `--sheet-back`    | `<xform>`  | Back side transform from the printer's `pwg-raster-document-sheet-back` attribute: `normal` (default), `flipped`, `rotated`, or `manual-tumble`. |

With `--media` pages are turned to the orientation of the media and centered
on it. Without it each raster page has the size of the PDF page. Apple Raster
needs the same horizontal and vertical resolution.

### Examples

Render every page to PNG (`output.png`, or `output-1.png`, `output-2.png`, ...):

```
./build/pdf2cairo -o output.png document.pdf
```

Render page 5 at 300 DPI:

```
./build/pdf2cairo -p 5 -r 300 -o high-res.png document.pdf
```

Analyze page 2 content stream:

```
./build/pdf2cairo --analyze -p 2 document.pdf
```

## Printing

### Driverless Printers

Ask the printer which raster formats, types, and resolutions it supports:

```
ipptool -tv ipp://printer.local/ipp/print get-printer-attributes.test | grep -E 'document-format-supported|pwg-raster-document|urf-supported'
```

Render the document with supported values, e.g. for a printer listing
`pwg-raster-document-type-supported = black_1,sgray_8`,
`pwg-raster-document-resolution-supported = 300dpi,600dpi`, and
`pwg-raster-document-sheet-back = rotated`, and send it with `ipptool`
(which uses the `.pwg` and `.urf` extensions for the document format):

```
./build/pdf2cairo -m image/pwg-raster --type sgray_8 -r 600 --media iso_a4_210x297mm \
    --sides two-sided-long-edge --sheet-back rotated -o document.pwg document.pdf
ipptool -tf document.pwg ipp://printer.local/ipp/print print-job.test
```

For an AirPrint printer listing `urf-supported = ...,RS300-600,SRGB24,W8,...`
use `-m image/urf -r 300 --type srgb_8 -o document.urf`.

The `ippeveprinter` test printer can stand in for a real printer:

```
ippeveprinter -f image/pwg-raster,image/urf -k -d /tmp/spool -p 8631 "Test Printer"
ipptool -tf document.pwg ipp://localhost:8631/ipp/print print-job.test
```

### Printer Drivers

CUPS printer driver filters read CUPS Raster. For example, to print to an HP
LaserJet with the `rastertohp` driver and its PPD file:

```
./build/pdf2cairo -m application/vnd.cups-raster --type black_1 -r 300 -o - document.pdf | \
    PPD=laserjet.ppd /usr/lib/cups/filter/rastertohp 1 user title 1 "" > document.pcl
```

The page size, color space, bit depth, and resolution must be ones the
driver supports.

## Testing

```
meson test -C build --print-errorlogs
```

Test output images are written to:

```
testfiles/renderer-output/
```

The raster tests write to `testfiles/renderer-output/raster/` and compare
the raster pages read back with libcups to the PNG output.

### Renderer regression baseline

`testfiles/tools/checkbaseline.py` compares libpdfrip's output with the
reference images in `testfiles/renderer-baseline/`. It checks the first five
pages of every sample PDF, independently of the Poppler quality check:

```
python3 testfiles/tools/checkbaseline.py --report build/baseline-report build/pdf2cairo
```

The check requires Python 3, numpy, Pillow, `pdfinfo` from Poppler, and the
Ubuntu `fonts-urw-base35` package. It uses `testfiles/baseline-fonts.conf`
to isolate font substitution from other fonts installed on the host. It
compares image dimensions and RGBA pixels exactly, and fails for changed,
missing or stale reference images. For changed pages, the report contains
the expected and actual images and, when dimensions match, a difference image.
CI uploads this report even when the check fails.

The initial references were rendered from commit
`0866109b7f0bd5aeb6a35385bdd4912a50901554` on Ubuntu 24.04 using PDFio 1.6.7.
Rendering can change with library or font versions, so generate updates in
an environment matching CI. After reviewing intentional changes, regenerate
and commit the reference images:

```
python3 testfiles/tools/checkbaseline.py --update build/pdf2cairo
```

An update replaces the references only after all pages render successfully.

### Output quality

`testfiles/tools/checkpages.py` draws the pages of all PDF files in
`testfiles/input/` (the first 5 pages of each file) with `pdf2cairo` and with
Poppler, and compares the pictures. It needs Python 3 with numpy and Pillow,
and the Poppler tools:

```
sudo apt-get install poppler-utils python3-numpy python3-pil fonts-urw-base35
python3 testfiles/tools/checkpages.py --report build/quality-report build/pdf2cairo
```

Every page gets a score, 0 is the same picture. A page with a score over the
limit fails. `build/quality-report/index.html` shows the pictures side by
side, the worst pages first. The CI runs this check for every pull request.

To add a page, put a PDF file with a new name in a directory of
`testfiles/input/`. Use only files that may be distributed and that have no
personal data in them. The pages in `testfiles/input/everyday/` were made for
this check with common programs. Their text is invented, and they embed only
free fonts (Liberation, Computer Modern, Inter, OpenSymbol).

Pages that are not drawn correctly yet are listed with a reason in
`testfiles/known-failures.txt`. They do not fail the check. When a change fixes
a listed page the check fails until the line is removed from the list. An
error, a crash, a timeout or a wrong page size always fails, also for a listed
page.

### Sample files with sources

Sample files in `testfiles/input/` can be generated from plain text
sources in `testfiles/src/`. The source of `testfiles/input/DIR/NAME.pdf` is
`testfiles/src/DIR/NAME.pdf.txt`. The sources are written from scratch for
this project. They contain no embedded fonts, no images and no other
third-party material, and they are under the same license as the project
(Apache License v2.0, see `LICENSE`).

A source holds the PDF objects and content streams as readable text. The
generator `testfiles/tools/mkpdf.py` (Python 3, standard library only) adds
the stream lengths, the cross-reference table and the trailer. To write all
sample files that have a source:

```
python3 testfiles/tools/mkpdf.py
```

To check that the sample files match their sources without writing anything:

```
python3 testfiles/tools/mkpdf.py --check
```

To change one of these sample files or to add a new one, edit or add the
source, run the generator and commit the source together with the PDF file.
The format of a source is described at the top of `testfiles/tools/mkpdf.py`.
The generator is not needed to build or to test the project.

## Contributing

Contributions are welcomed. All pull requests must:

* Pass the existing test suite (`meson test -C build --print-errorlogs`).
* Follow the current code structure and formatting conventions.


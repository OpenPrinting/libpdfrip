#!/usr/bin/env python3
#
# Generator for the sample PDF files that have a plain text source.
#
# Copyright 2026 Gati Varshney
#
# Licensed under Apache License v2.0.  See the file "LICENSE" for more
# information.
#
# Usage:
#
#   python3 testfiles/tools/mkpdf.py [--check] [SOURCE ...]
#
# Without SOURCE all files testfiles/src/**/*.pdf.txt are used.  The source
# testfiles/src/DIR/NAME.pdf.txt is written to testfiles/input/DIR/NAME.pdf.
# With --check nothing is written, the existing PDF files are compared with
# what would be written.  The exit status is 0 on success and 1 on any error
# or difference.
#
# Format of a source (ASCII text, lines end with a line feed):
#
#   - A line that starts with "#" is a comment.  Comments are left out of
#     the PDF file, also inside a stream.
#   - The objects are written as in a PDF file, "N 0 obj" ... "endobj",
#     numbered 1, 2, 3, ... in this order.  Empty lines between the objects
#     are ignored.  Everything else inside an object is copied as it is.
#   - A stream is written as its dictionary, a line "stream", the data and
#     a line "endstream".  The dictionary must not have a /Length entry,
#     the generator adds it as the last entry.
#   - One object must be the catalog (/Type /Catalog).
#
# The generator writes the header "%PDF-1.4", the objects, the
# cross-reference table, the trailer with /Size and /Root, and "startxref"
# with the offset of the cross-reference table.
#

import argparse
import os
import re
import sys

TESTFILES = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC_DIR = os.path.join(TESTFILES, 'src')
OUT_DIR = os.path.join(TESTFILES, 'input')
SUFFIX = '.pdf.txt'


class SourceError(Exception):
    pass


def build(path):
    """Return the bytes of the PDF file for the source 'path'."""

    with open(path, 'rb') as f:
        data = f.read()

    def fail(lineno, message):
        raise SourceError('%s:%d: %s' % (path, lineno, message))

    if b'\r' in data:
        fail(data[:data.index(b'\r')].count(b'\n') + 1,
             'carriage return found, lines must end with a line feed only')
    for lineno, line in enumerate(data.split(b'\n'), 1):
        if any(c > 126 or (c < 32 and c != 9) for c in line):
            fail(lineno, 'character outside of printable ASCII')
    if data and not data.endswith(b'\n'):
        fail(data.count(b'\n') + 1, 'the last line does not end with a line feed')

    objects = []        # Body of each object, without "N 0 obj" and "endobj"
    catalog = 0         # Number of the catalog object
    body = None         # Lines of the current object, None between objects
    start = 0           # Line of the current "N 0 obj"
    stream = None       # Lines of the current stream, None outside of one
    stream_start = 0    # Line of the current "stream"
    stream_done = False # The current object has had its stream

    lineno = 0
    for lineno, line in enumerate(data.decode('ascii').split('\n')[:-1], 1):
        if line.startswith('#'):
            continue

        if stream is not None:
            if line != 'endstream':
                stream.append(line)
                continue
            dictionary = '\n'.join(body).rstrip()
            if not dictionary.startswith('<<') or not dictionary.endswith('>>'):
                fail(stream_start, 'no dictionary "<< ... >>" before "stream"')
            if re.search(r'/Length(?![A-Za-z0-9])', dictionary):
                fail(stream_start, 'remove /Length from the stream dictionary, '
                                   'the generator adds it')
            content = '\n'.join(stream)
            body = ['%s /Length %d >>' % (dictionary[:-2].rstrip(), len(content)),
                    'stream', content, 'endstream']
            stream = None
            stream_done = True
        elif body is None:
            if line.strip() == '':
                continue
            m = re.fullmatch(r'(\d+) 0 obj', line)
            if not m or int(m.group(1)) != len(objects) + 1:
                fail(lineno, 'expected "%d 0 obj"' % (len(objects) + 1))
            body = []
            start = lineno
            stream_done = False
        elif line == 'endobj':
            if not body:
                fail(lineno, 'object %d is empty' % (len(objects) + 1))
            text = '\n'.join(body)
            if re.search(r'/Type\s*/Catalog(?![A-Za-z0-9])', text):
                if catalog:
                    fail(start, 'second catalog, object %d is one already' % catalog)
                catalog = len(objects) + 1
            objects.append(text)
            body = None
        elif stream_done:
            fail(lineno, 'expected "endobj" after "endstream"')
        elif line == 'stream':
            stream = []
            stream_start = lineno
        elif re.fullmatch(r'\d+ \d+ obj', line):
            fail(lineno, '"endobj" is missing for the object of line %d' % start)
        else:
            body.append(line)

    if stream is not None:
        fail(stream_start, '"endstream" is missing for this stream')
    if body is not None:
        fail(start, '"endobj" is missing for this object')
    if not objects:
        fail(lineno + 1, 'no object found')
    if not catalog:
        fail(lineno + 1, 'no catalog object (/Type /Catalog) found')

    out = b'%PDF-1.4\n'
    offsets = []
    for number, text in enumerate(objects, 1):
        offsets.append(len(out))
        out += ('%d 0 obj\n%s\nendobj\n' % (number, text)).encode('ascii')
    xref = len(out)
    out += ('xref\n0 %d\n0000000000 65535 f \n' % (len(objects) + 1)).encode('ascii')
    for offset in offsets:
        out += ('%010d 00000 n \n' % offset).encode('ascii')
    out += ('trailer\n<< /Size %d /Root %d 0 R >>\nstartxref\n%d\n%%%%EOF\n'
            % (len(objects) + 1, catalog, xref)).encode('ascii')
    return out


def find_sources():
    """Return all sources below testfiles/src, sorted."""

    found = []
    for directory, _, names in os.walk(SRC_DIR):
        found += [os.path.join(directory, n) for n in names if n.endswith(SUFFIX)]
    return sorted(found)


def output_path(source):
    """Return the name of the PDF file for a source."""

    relative = os.path.relpath(os.path.abspath(source), SRC_DIR)
    if relative.startswith(os.pardir) or not relative.endswith(SUFFIX):
        raise SourceError('%s: a source must be below %s and end with %s'
                          % (source, os.path.relpath(SRC_DIR), SUFFIX))
    return os.path.join(OUT_DIR, relative[:-len('.txt')])


def main():
    parser = argparse.ArgumentParser(
        description='Write the sample PDF files that have a plain text source.')
    parser.add_argument('--check', action='store_true',
                        help='do not write, compare the existing PDF files')
    parser.add_argument('sources', metavar='SOURCE', nargs='*',
                        help='source (default: all below testfiles/src)')
    args = parser.parse_args()

    sources = args.sources or find_sources()
    if not sources:
        print('mkpdf.py: no source found below %s' % os.path.relpath(SRC_DIR),
              file=sys.stderr)
        return 1

    status = 0
    for source in sources:
        try:
            output = output_path(source)
            pdf = build(source)
            name = os.path.relpath(output)
            if args.check:
                with open(output, 'rb') as f:
                    same = f.read() == pdf
                print('%s: %s' % (name, 'up to date' if same else 'DIFFERENT'))
                if not same:
                    status = 1
            else:
                os.makedirs(os.path.dirname(output), exist_ok=True)
                with open(output, 'wb') as f:
                    f.write(pdf)
                print('%s: written, %d bytes' % (name, len(pdf)))
        except (SourceError, OSError) as e:
            print('mkpdf.py: %s' % e, file=sys.stderr)
            status = 1
    return status


if __name__ == '__main__':
    sys.exit(main())

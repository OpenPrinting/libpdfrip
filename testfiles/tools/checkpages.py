#!/usr/bin/env python3
#
# Output quality check: compares the pages drawn by libpdfrip and Poppler.
#
# Copyright 2026 Gati Varshney
#
# Licensed under Apache License v2.0.  See the file "LICENSE" for more
# information.
#
# Usage:
#
#   python3 testfiles/tools/checkpages.py [--report DIR] PDF2CAIRO
#
# Draws the first pages of all files testfiles/input/**/*.pdf with PDF2CAIRO
# and with pdftocairo from Poppler, and gives each page a score from 0 (same
# picture) to 255.  A page over LIMIT fails, unless it is listed in
# testfiles/known-failures.txt.  A listed page that is not over LIMIT fails
# too, so that the list stays true.  The exit status is 0 if no page fails
# and 1 on any failure or error.
#
# With --report the pictures and an index.html are written to DIR.
#
# Needs numpy, Pillow and the Poppler command line tools.
#

import argparse
import concurrent.futures
import glob
import html
import os
import re
import shutil
import subprocess
import sys
import tempfile
from urllib.parse import quote

import numpy as np
from PIL import Image

TESTFILES = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KNOWN = os.path.join(TESTFILES, 'known-failures.txt')

LIMIT = 15.0        # Highest score of a good page
DPI = '100'
MAX_PAGES = 5       # Pages to check per file
MAX_SIZE_DIFF = 2   # Pixels
TIMEOUT = 60        # Seconds
BLUR = 5            # Pixels
TILE = 20           # Pixels

KINDS = ('poppler', 'libpdfrip', 'diff')    # Pictures of a page


class PageError(Exception):
    pass


def run(*command):
    """Run a command and return its standard output."""

    name = os.path.basename(command[0])
    try:
        result = subprocess.run(command, stdout=subprocess.PIPE,
                                stderr=subprocess.DEVNULL, timeout=TIMEOUT)
    except subprocess.TimeoutExpired:
        raise PageError('%s timed out' % name)
    if result.returncode:
        raise PageError('%s failed with status %d' % (name, result.returncode))
    return result.stdout.decode('utf-8', 'replace')


def load(path, name):
    try:
        with Image.open(path) as image:
            # Channels first, 16 bits are enough for the sums of the blur
            picture = np.asarray(image.convert('RGB'), dtype=np.int16)
            return picture.transpose(2, 0, 1)
    except OSError:
        raise PageError('%s wrote no picture' % name)


def box_sum(a, size):
    """Return the sums of all size x size boxes inside of a (y, x) array."""

    h, w = a.shape[-2] - size + 1, a.shape[-1] - size + 1
    a = sum(a[..., i:i + h, :] for i in range(size))
    return sum(a[..., i:i + w] for i in range(size))


def compare(a, b):
    """Return the score and the difference picture of two pictures."""

    # Blur, and allow a shift of one pixel, so that anti-aliasing and
    # rounding do not count.  'b' keeps a border of one pixel for the shift.
    h, w = a.shape[1:]
    r = BLUR // 2
    a = box_sum(np.pad(a, ((0, 0), (r, r), (r, r)), 'edge'), BLUR)
    r += 1
    b = box_sum(np.pad(b, ((0, 0), (r, r), (r, r)), 'edge'), BLUR)
    diff = np.min([np.abs(a - b[:, y:y + h, x:x + w]).max(axis=0)
                   for y in range(3) for x in range(3)], axis=0)
    diff = diff.astype(np.float64) / BLUR ** 2

    # The score is the worst tile, so that a small fault on a large page
    # counts.  All positions are used, a grid would split a fault that is on
    # the border of two tiles.
    tile = min(TILE, h, w)
    return box_sum(diff, tile).max() / tile ** 2, diff


def check_page(pdf2cairo, path, page, outdir):
    """Draw and compare one page, return the score."""

    base = os.path.join(outdir, '%s-%d-' % (os.path.basename(path), page))
    for kind in KINDS:
        # Do not compare pictures of an earlier run
        if os.path.exists(base + kind + '.png'):
            os.remove(base + kind + '.png')

    run('pdftocairo', '-png', '-singlefile', '-cropbox', '-r', DPI,
        '-f', str(page), '-l', str(page), path, base + 'poppler')
    run(pdf2cairo, '-r', DPI, '-p', str(page), '-o', base + 'libpdfrip.png',
        path)
    a = load(base + 'poppler.png', 'pdftocairo')
    b = load(base + 'libpdfrip.png', 'pdf2cairo')

    (ah, aw), (bh, bw) = a.shape[1:], b.shape[1:]
    if max(abs(ah - bh), abs(aw - bw)) > MAX_SIZE_DIFF:
        raise PageError('size is %dx%d, not %dx%d' % (bw, bh, aw, ah))

    h, w = min(ah, bh), min(aw, bw)
    score, diff = compare(a[:, :h, :w], b[:, :h, :w])
    Image.fromarray((255 - diff).astype(np.uint8)).save(base + 'diff.png')
    return score


def count_pages(path):
    try:
        info = run('pdfinfo', path)
    except PageError as e:
        sys.exit('ERROR: %s: %s' % (path, e))
    match = re.search(r'^Pages: +([1-9]\d*)', info, re.M)
    if not match:
        sys.exit('ERROR: %s has no pages' % path)
    return int(match.group(1))


def read_known():
    """Return the reasons in the list of known failures by file and page."""

    known = {}
    with open(KNOWN, encoding='utf-8') as f:
        for line in f:
            if line.strip() and not line.startswith('#'):
                try:
                    name, page, reason = line.split(None, 2)
                    known[name, int(page)] = reason.strip()
                except ValueError:
                    sys.exit('ERROR: bad line in %s: %s' % (KNOWN, line))
    return known


def write_report(outdir, results):
    with open(os.path.join(outdir, 'index.html'), 'w', encoding='utf-8') as f:
        f.write('<!DOCTYPE html>\n<meta charset="utf-8">\n'
                '<title>libpdfrip output quality</title>\n'
                '<style>img { width: 32%; border: 1px solid gray }</style>\n'
                '<h1>Poppler, libpdfrip, difference</h1>\n')
        for score, name, page, status, remark in results:
            f.write('<h2>%s</h2>\n' % html.escape(
                '%s page %d: %.1f %s %s' % (name, page, score, status, remark)))
            for kind in KINDS:
                src = '%s-%d-%s.png' % (name, page, kind)
                if os.path.exists(os.path.join(outdir, src)):
                    f.write('<a href="%s"><img src="%s" alt="%s"></a>\n' %
                            (quote(src), quote(src), kind))


def main():
    parser = argparse.ArgumentParser(
        description='Compare the pages drawn by libpdfrip and Poppler.')
    parser.add_argument('--report', metavar='DIR',
                        help='write the pictures and an index.html to DIR')
    parser.add_argument('pdf2cairo', metavar='PDF2CAIRO')
    args = parser.parse_args()

    for tool in ('pdfinfo', 'pdftocairo', args.pdf2cairo):
        if not shutil.which(tool):
            sys.exit('ERROR: %s not found' % tool)
    pdf2cairo = os.path.abspath(shutil.which(args.pdf2cairo))

    files = sorted(glob.glob(os.path.join(TESTFILES, 'input', '**', '*.pdf'),
                             recursive=True), key=os.path.basename)
    names = [os.path.basename(path) for path in files]
    if not files:
        sys.exit('ERROR: no PDF files in testfiles/input')
    if len(set(names)) < len(names):
        sys.exit('ERROR: two PDF files in testfiles/input have the same name')

    pages = [(path, page) for path in files
             for page in range(1, min(count_pages(path), MAX_PAGES) + 1)]
    known = read_known()
    for name, page in known.keys() - {(os.path.basename(path), page)
                                      for path, page in pages}:
        sys.exit('ERROR: %s page %d is in %s, but is not checked' %
                 (name, page, KNOWN))

    def check(item):
        path, page = item
        name = os.path.basename(path)
        reason = known.get((name, page))
        try:
            score = check_page(pdf2cairo, path, page, outdir)
        except PageError as e:
            # No picture or a wrong size, this is never a known failure
            return 255.0, name, page, 'FAIL', str(e)
        if score <= LIMIT:
            if reason:
                return (score, name, page, 'FAIL',
                        'fixed, remove it from the list')
            return score, name, page, 'ok', ''
        if reason:
            return score, name, page, 'known', reason
        return score, name, page, 'FAIL', 'differs from Poppler'

    with tempfile.TemporaryDirectory() as tempdir:
        outdir = args.report or tempdir
        os.makedirs(outdir, exist_ok=True)
        with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
            results = list(pool.map(check, pages))
        for score, name, page, status, remark in results:
            print('%-5s %5.1f  %s %d  %s' % (status, score, name, page, remark))
        if args.report:
            write_report(outdir, sorted(results, reverse=True))

    count = [result[3] for result in results].count
    print('%d pages: %d ok, %d known failures, %d failed (limit %.1f)' %
          (len(results), count('ok'), count('known'), count('FAIL'), LIMIT))
    return 1 if count('FAIL') else 0


if __name__ == '__main__':
    sys.exit(main())

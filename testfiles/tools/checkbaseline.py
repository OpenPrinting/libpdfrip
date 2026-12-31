#!/usr/bin/env python3
#
# Compare libpdfrip's output with explicitly updated reference images.
#

import argparse
import glob
import os
import shutil
import sys
import tempfile

from PIL import Image, ImageChops

from checkpages import DPI, MAX_PAGES, PageError, TESTFILES, count_pages, run

BASELINE = os.path.join(TESTFILES, 'renderer-baseline')
FONT_CONFIG = os.path.join(TESTFILES, 'baseline-fonts.conf')
FONT_DIR = '/usr/share/fonts/opentype/urw-base35'
SUFFIX = '-libpdfrip.png'


def pages_to_check():
    files = sorted(glob.glob(os.path.join(TESTFILES, 'input', '**', '*.pdf'),
                             recursive=True), key=os.path.basename)
    if not files:
        raise PageError('no PDF files in testfiles/input')
    names = [os.path.basename(path) for path in files]
    if len(set(names)) != len(names):
        raise PageError('two PDF files in testfiles/input have the same name')
    return [(path, page) for path in files
            for page in range(1, min(count_pages(path), MAX_PAGES) + 1)]


def image_name(path, page):
    return '%s-%d%s' % (os.path.basename(path), page, SUFFIX)


def load_image(path):
    try:
        with Image.open(path) as image:
            return image.convert('RGBA')
    except OSError as e:
        raise PageError('cannot read %s: %s' % (path, e)) from e


def save_difference(expected, actual, path):
    channels = ImageChops.difference(expected, actual).split()
    difference = Image.merge('RGB', tuple(ImageChops.lighter(channel, channels[3])
                                         for channel in channels[:3]))
    difference.save(path)


def check_baseline(renderer, pages, baseline, update=False, report=None):
    names = {image_name(path, page) for path, page in pages}
    existing = {os.path.basename(path) for path in
                glob.glob(os.path.join(baseline, '*' + SUFFIX))}
    failures = 0

    with tempfile.TemporaryDirectory() as tempdir:
        for path, page in pages:
            name = image_name(path, page)
            actual_path = os.path.join(tempdir, name)
            expected_path = os.path.join(baseline, name)
            try:
                run(renderer, '-r', DPI, '-p', str(page), '-o', actual_path, path)
                actual = load_image(actual_path)
                if update:
                    continue
                if name not in existing:
                    raise PageError('baseline image is missing')
                expected = load_image(expected_path)
                if actual.size != expected.size:
                    message = 'size is %s, expected %s' % (actual.size, expected.size)
                elif actual.tobytes() != expected.tobytes():
                    message = 'pixels differ'
                else:
                    print('ok    %s' % name)
                    continue
                if report:
                    os.makedirs(report, exist_ok=True)
                    stem = name[:-len(SUFFIX)]
                    shutil.copyfile(expected_path, os.path.join(report, stem + '-expected.png'))
                    shutil.copyfile(actual_path, os.path.join(report, stem + '-actual.png'))
                    if actual.size == expected.size:
                        save_difference(expected, actual, os.path.join(report, stem + '-diff.png'))
                raise PageError(message)
            except PageError as e:
                print('FAIL  %s: %s' % (name, e), file=sys.stderr)
                failures += 1

        if update and not failures:
            os.makedirs(baseline, exist_ok=True)
            for name in sorted(names):
                shutil.copyfile(os.path.join(tempdir, name), os.path.join(baseline, name))
            for name in sorted(existing - names):
                os.remove(os.path.join(baseline, name))
            print('Updated %d baseline images' % len(names))
        elif not update:
            for name in sorted(existing - names):
                print('FAIL  %s: baseline image has no matching page' % name, file=sys.stderr)
                failures += 1

    print('%d pages, %d failures' % (len(pages), failures))
    return 1 if failures else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--update', action='store_true',
                        help='replace reference images after all pages render successfully')
    parser.add_argument('--report', metavar='DIR',
                        help='write expected, actual and difference images for failures')
    parser.add_argument('pdf2cairo', metavar='PDF2CAIRO')
    args = parser.parse_args()

    if args.update and args.report:
        parser.error('--report cannot be used with --update')
    for tool in ('pdfinfo', args.pdf2cairo):
        if not shutil.which(tool):
            parser.error('%s not found' % tool)
    if not os.path.isfile(os.path.join(FONT_DIR, 'NimbusSans-Regular.otf')):
        parser.error('URW fonts not found in %s (install fonts-urw-base35)' % FONT_DIR)
    if not os.path.isfile(FONT_CONFIG):
        parser.error('font configuration not found: %s' % FONT_CONFIG)

    try:
        os.environ['FONTCONFIG_FILE'] = FONT_CONFIG
        return check_baseline(os.path.abspath(shutil.which(args.pdf2cairo)),
                              pages_to_check(), BASELINE, args.update, args.report)
    except PageError as e:
        print('ERROR: %s' % e, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())

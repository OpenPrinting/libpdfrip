#!/usr/bin/env python3

import contextlib
import io
import os
import tempfile
import unittest
from unittest.mock import patch

from PIL import Image

import checkbaseline
from checkpages import PageError


class BaselineTest(unittest.TestCase):
    def setUp(self):
        self.output = io.StringIO()
        self.stdout = contextlib.redirect_stdout(self.output)
        self.stderr = contextlib.redirect_stderr(self.output)
        self.stdout.__enter__()
        self.stderr.__enter__()
        self.addCleanup(self.stdout.__exit__, None, None, None)
        self.addCleanup(self.stderr.__exit__, None, None, None)

    def test_compare_pixels_and_report_changes(self):
        with tempfile.TemporaryDirectory() as tempdir:
            baseline = os.path.join(tempdir, 'baseline')
            report = os.path.join(tempdir, 'report')
            os.mkdir(baseline)
            name = checkbaseline.image_name('sample.pdf', 1)
            Image.new('RGB', (2, 2), 'white').save(os.path.join(baseline, name))
            pages = [('sample.pdf', 1)]

            def render(*command):
                Image.new('RGB', (2, 2), self.color).save(command[-2])

            with patch.object(checkbaseline, 'run', side_effect=render):
                self.color = 'white'
                self.assertEqual(checkbaseline.check_baseline('renderer', pages, baseline), 0)
                self.color = 'black'
                self.assertEqual(checkbaseline.check_baseline('renderer', pages, baseline,
                                                              report=report), 1)
            self.assertTrue(os.path.isfile(os.path.join(report, 'sample.pdf-1-expected.png')))
            self.assertTrue(os.path.isfile(os.path.join(report, 'sample.pdf-1-actual.png')))
            self.assertTrue(os.path.isfile(os.path.join(report, 'sample.pdf-1-diff.png')))

    def test_size_and_transparency_changes_fail(self):
        with tempfile.TemporaryDirectory() as baseline:
            name = checkbaseline.image_name('sample.pdf', 1)
            Image.new('RGBA', (2, 2), (255, 255, 255, 255)).save(os.path.join(baseline, name))
            pages = [('sample.pdf', 1)]

            def render(*command):
                self.image.save(command[-2])

            with patch.object(checkbaseline, 'run', side_effect=render):
                self.image = Image.new('RGBA', (3, 2), (255, 255, 255, 255))
                self.assertEqual(checkbaseline.check_baseline('renderer', pages, baseline), 1)
                self.image = Image.new('RGBA', (2, 2), (255, 255, 255, 0))
                self.assertEqual(checkbaseline.check_baseline('renderer', pages, baseline), 1)

    def test_missing_and_stale_baseline_images_fail(self):
        with tempfile.TemporaryDirectory() as baseline:
            Image.new('RGB', (1, 1), 'white').save(os.path.join(
                baseline, checkbaseline.image_name('old.pdf', 1)))

            def render(*command):
                Image.new('RGB', (1, 1), 'white').save(command[-2])

            with patch.object(checkbaseline, 'run', side_effect=render):
                self.assertEqual(checkbaseline.check_baseline(
                    'renderer', [('new.pdf', 1)], baseline), 1)

    def test_failed_update_preserves_baseline(self):
        with tempfile.TemporaryDirectory() as baseline:
            name = checkbaseline.image_name('sample.pdf', 1)
            original = os.path.join(baseline, name)
            Image.new('RGB', (1, 1), 'white').save(original)
            with open(original, 'rb') as image:
                before = image.read()

            def render(*command):
                if command[-1] == 'broken.pdf':
                    raise PageError('render failed')
                Image.new('RGB', (1, 1), 'black').save(command[-2])

            with patch.object(checkbaseline, 'run', side_effect=render):
                self.assertEqual(checkbaseline.check_baseline(
                    'renderer', [('sample.pdf', 1), ('broken.pdf', 1)], baseline,
                    update=True), 1)
            with open(original, 'rb') as image:
                self.assertEqual(image.read(), before)

    def test_successful_update_replaces_and_removes_images(self):
        with tempfile.TemporaryDirectory() as baseline:
            stale = os.path.join(baseline, checkbaseline.image_name('old.pdf', 1))
            Image.new('RGB', (1, 1), 'white').save(stale)
            name = checkbaseline.image_name('new.pdf', 1)

            def render(*command):
                Image.new('RGB', (1, 1), 'black').save(command[-2])

            with patch.object(checkbaseline, 'run', side_effect=render):
                self.assertEqual(checkbaseline.check_baseline(
                    'renderer', [('new.pdf', 1)], baseline, update=True), 0)
            self.assertFalse(os.path.exists(stale))
            with Image.open(os.path.join(baseline, name)) as image:
                self.assertEqual(image.convert('RGB').getpixel((0, 0)), (0, 0, 0))


if __name__ == '__main__':
    unittest.main()

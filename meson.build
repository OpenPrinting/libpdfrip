project(
  'libpdfrip',
  'c',
  meson_version: '>=0.60.0',
  default_options: ['debug=true', 'warning_level=1'],
)

pdfio_dep = dependency('pdfio')
cairo_dep = dependency('cairo')
freetype_dep = dependency('freetype2')
fontconfig_dep = dependency('fontconfig')
libjpeg_dep = dependency('libjpeg')
zlib_dep = dependency('zlib')
cups_dep = dependency('cups', version: '>=2.3')
m_dep = meson.get_compiler('c').find_library('m', required: false)

project_deps = [
  pdfio_dep,
  cairo_dep,
  freetype_dep,
  fontconfig_dep,
  libjpeg_dep,
  zlib_dep,
  cups_dep,
  m_dep,
]

project_includes = include_directories(
  'source/pdf',
  'source/cairo',
  'source/raster',
  'source/tools/pdf2cairo',
)

pdfrip = static_library(
  'pdfrip',
  files(
    'source/cairo/cairo-device.c',
    'source/cairo/cairo-image.c',
    'source/cairo/cairo-path.c',
    'source/cairo/cairo-shading.c',
    'source/cairo/cairo-state.c',
    'source/cairo/cairo-text.c',
    'source/pdf/pdfops.c',
    'source/pdf/parser.c',
    'source/pdf/pdf-image.c',
    'source/pdf/pdf-shading.c',
    'source/pdf/pdf-text.c',
    'source/raster/raster.c',
  ),
  dependencies: project_deps,
  include_directories: project_includes,
)

pdf2cairo = executable(
  'pdf2cairo',
  'source/tools/pdf2cairo/pdf2cairo.c',
  link_with: pdfrip,
  dependencies: project_deps,
  include_directories: project_includes,
)

test_runner = executable('testpdf2cairo', 'testpdf2cairo.c')

test(
  'renderer',
  test_runner,
  args: [pdf2cairo.full_path()],
  workdir: meson.project_source_root(),
)

testraster = executable(
  'testraster',
  'testraster.c',
  dependencies: [cairo_dep, cups_dep],
)

test(
  'raster',
  testraster,
  args: [pdf2cairo.full_path()],
  workdir: meson.project_source_root(),
)

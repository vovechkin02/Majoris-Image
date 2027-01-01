# Native image codecs remain confined to the private sandbox worker.
png_dep = dependency('libpng', version: '>=1.6')
zlib_dep = dependency('zlib')
lcms_dep = dependency('lcms2', version: '>=2.14')
jpeg_dep = dependency('libjpeg')
tiff_dep = dependency('libtiff-4', version: '>=4.5')
webp_dep = dependency('libwebp')
webp_demux_dep = dependency('libwebpdemux')
# Some Debian giflib packages do not install a pkg-config file.
gif_dep = dependency('libgif', required: false)
if not gif_dep.found()
  gif_dep = meson.get_compiler('c').find_library('gif', required: true)
endif
avif_dep = dependency('libavif', version: '>=1.2')
heif_dep = dependency('libheif', version: '>=1.19')
jxl_dep = dependency('libjxl', version: '>=0.11')
exr_dep = dependency('OpenEXR', version: '>=3.1')
# Ultra HDR JPEG decoding and the test-only HEVC gain-map qualification tool.
uhdr_dep = dependency('libuhdr', version: '>=2.0.1')
# The isolated texture readers use CPU-only upstream codecs for complex block formats.
zstd_dep = dependency('libzstd', version: '>=1.5')
openjpeg_dep = dependency('libopenjp2', version: '>=2.5')
raw_dep = dependency('libraw', version: '>=0.21')
rsvg_dep = dependency('librsvg-2.0', version: '>=2.54')
cairo_dep = dependency('cairo')
ktx_dep = meson.get_compiler('cpp').find_library('ktx', required: true)
astc_dep = meson.get_compiler('cpp').find_library('astcenc', required: true)
detex_dep = meson.get_compiler('cpp').find_library('detex', required: true)
if not meson.get_compiler('cpp').has_header('ktx.h') or not meson.get_compiler('cpp').has_header('astcenc.h')
  error('Install the KTX-Software and astcenc development headers as documented in README.md')
endif
if not meson.get_compiler('cpp').has_header('detex.h')
  error('Install the detex development library as documented in README.md')
endif
if not meson.get_compiler('cpp').has_header('bcdec.h')
  error('Install the upstream bcdec.h header as documented in README.md')
endif
math_dep = meson.get_compiler('c').find_library('m', required: true)
find_program('/usr/bin/bwrap', required: true)
find_program('/usr/bin/prlimit', required: true)
decode_worker = executable(
  'majoris-image-decode',
  ['decode-worker.c', 'encoded-input.c', 'orientation.c', 'linear-readers.c', 'modern-readers.c',
   'jxl-reader.c', 'ultra-hdr-reader.c', 'exr-reader.cpp', 'color-profile.c', 'apple-gain-map.c',
   'heif-gain-color.c', 'legacy-readers.c', 'icon-readers.c',
   'texture-readers.c', 'texture-codecs.cpp', 'jp2-reader.c',
   'psd-reader.c', 'svg-reader.c', 'raw-reader.c', 'apng-reader.c'],
  dependencies: [png_dep, zlib_dep, lcms_dep, jpeg_dep, tiff_dep, webp_dep,
                 webp_demux_dep, gif_dep, math_dep, avif_dep, heif_dep, jxl_dep, exr_dep, uhdr_dep,
                 zstd_dep, ktx_dep, astc_dep, detex_dep, openjpeg_dep, raw_dep, rsvg_dep, gobject_dep, cairo_dep],
  install: true,
  install_dir: get_option('libexecdir'),
)

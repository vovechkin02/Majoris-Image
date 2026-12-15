project(
  'majoris-image',
  ['c', 'cpp', 'vala'],
  version: '0.1.39',
  meson_version: '>=1.3.0',
  default_options: ['c_std=gnu11', 'cpp_std=c++17', 'warning_level=2'],
)

pkgconfig = import('pkgconfig')
python = import('python').find_installation('python3')
if not python.language_version().version_compare('>=3.11')
  error('Python 3.11 or later is required for development checks.')
endif
vala_compiler = meson.get_compiler('vala')
if not vala_compiler.version().version_compare('>=0.56.0')
  error('Vala 0.56 or later is required.')
endif

# GTK 4.18 is the intended baseline for the later color-aware rendering path.
glib_dep = dependency('glib-2.0', version: '>=2.82')
gobject_dep = dependency('gobject-2.0', version: '>=2.82')
gio_dep = dependency('gio-2.0', version: '>=2.82')
gtk_dep = dependency('gtk4', version: '>=4.18')
image_deps = [glib_dep, gobject_dep, gio_dep, gtk_dep]

add_project_arguments('--target-glib=2.82', language: 'vala')
subdir('src')
subdir('tests')

summary({
  'Milestone': 'Priority 14: Complete format and hardware qualification',
  'Image decoding': 'Static raster, HDR/modern, legacy, texture/icon, composites, vector and RAW',
  'HDR presentation': 'Color-tagged textures, conservative surface feedback and cached SDR fallback',
  'GTK': gtk_dep.version(),
}, section: 'Majoris Image')

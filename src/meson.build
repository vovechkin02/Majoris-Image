# Keep the Vala target above both the core and GTK sources.
subdir('worker')
subdir('gtk')

image_lib = shared_library(
  'majoris-image',
  image_sources,
  dependencies: image_deps + [math_dep, wayland_dep],
  include_directories: include_directories('.', 'gtk', 'core'),
  vala_header: 'majoris-image.h',
  vala_vapi: 'majoris-image.vapi',
  vala_gir: 'MajorisImage-0.1.gir',
  vala_args: ['--hide-internal', '--shared-library=libmajoris-image.so.1'],
  link_args: ['-Wl,--version-script=' + (meson.current_source_dir() / 'gtk' / 'exports.map')],
  link_depends: files('gtk/exports.map'),
  # Native ABI 1 is independent of the product's 0.x release version.
  version: '1.0.0',
  soversion: '1',
  install: true,
  install_dir: [
    get_option('libdir'),
    false, # Install the filtered compiler-generated header.
    get_option('datadir') / 'vala' / 'vapi',
    false, # Install the corrected GIR from the gir subdirectory, not the raw output.
  ],
)

image_dep = declare_dependency(
  link_with: image_lib,
  include_directories: include_directories('.', 'gtk'),
  dependencies: image_deps,
)

install_data(
  'gtk/majoris-image.deps',
  install_dir: get_option('datadir') / 'vala' / 'vapi',
  install_mode: 'rw-r--r--',
)
pkgconfig.generate(
  image_lib,
  name: 'Majoris Image',
  description: 'Reusable GTK4 image viewing control',
  filebase: 'majoris-image',
  subdirs: 'majoris-image',
  requires: ['gtk4 >= 4.18', 'glib-2.0 >= 2.82', 'gobject-2.0 >= 2.82', 'gio-2.0 >= 2.82'],
)

raw_gir = meson.current_build_dir() / 'MajorisImage-0.1.gir'
raw_header = meson.current_build_dir() / 'majoris-image.h'
subdir('gtk/gir')

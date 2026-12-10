gtk = dependency('gtk4', version: '>=4.16')
gtk_wayland = dependency('gtk4-wayland', version: '>=4.16')
wayland = dependency('wayland-client', version: '>=1.23')
wayland_protocols = dependency('wayland-protocols', version: '>=1.41')
wayland_scanner = find_program('wayland-scanner')
color_protocol = wayland_protocols.get_variable(pkgconfig: 'pkgdatadir') / 'staging/color-management/color-management-v1.xml'
color_header = custom_target(
  'ImageKit Wayland color management header',
  input: color_protocol,
  output: 'image-color-management-client.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'],
)
color_code = custom_target(
  'ImageKit Wayland color management code',
  input: color_protocol,
  output: 'image-color-management-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'],
)
gtk_deps = [core_api, gtk, gee, math]
gtk_flags = ['--shared-library=libmajoris-image-gtk4.so.3', '--hide-internal', '--define=GTK_DECODER_POLICY']
gtk_decoder_policy_source = configure_file(
  input: '../core/decoding/decoder-policy.vala',
  output: 'decoder-policy-impl.vala',
  copy: true,
)

# Keep native Wayland dependencies out of valac's package list.
gtk_native_library = static_library(
  'imagekit-gtk-native',
  'hdr-presentation.c',
  '../../native/hdr-transfer.c',
  'output-feedback.c',
  color_header,
  color_code,
  'image-texture.c',
  dependencies: [gtk, gtk_wayland, wayland, gio, math],
  include_directories: include_directories('.', '../../native'),
  pic: true,
)

gtk_library = shared_library(
  'majoris-image-gtk4',
  'image-view-types.vala',
  'presentation-types.vala',
  'image-view.vala',
  'image-canvas.vala',
  'crop-region.vala',
  'image-crop-view.vala',
  gtk_decoder_policy_source,
  'animation-controller.vala',
  'tile-cache.vala',
  'viewport-transform.vala',
  'presentation.vala',
  'presentation-texture.vala',
  dependencies: gtk_deps,
  link_whole: gtk_native_library,
  vala_args: gtk_flags,
  include_directories: include_directories('.'),
  # ABI 3 is the scope-reduced development interface.
  version: abi_library_version,
  soversion: '3',
  install: true,
  vala_header: 'majoris-image-gtk4.h',
  vala_vapi: 'majoris-image-gtk4-1.vapi',
  vala_gir: 'ImageKitGtk-3.0.gir',
  install_dir: [
    get_option('libdir'),
    get_option('includedir') / 'majoris-image-gtk4-1',
    get_option('datadir') / 'vala/vapi',
    get_option('datadir') / 'gir-1.0',
  ],
)
if gir_compiler.found()
  custom_target(
    'ImageKitGtk typelib',
    output: 'ImageKitGtk-3.0.typelib',
    command: [
      gir_compiler,
      '--includedir=' + core_gir_dir,
      '-o',
      '@OUTPUT@',
      meson.current_build_dir() / 'ImageKitGtk-3.0.gir',
    ],
    depends: [gtk_library, core_typelib],
    install: true,
    install_dir: get_option('libdir') / 'girepository-1.0',
  )
endif
gtk_api = declare_dependency(
  link_with: gtk_library,
  dependencies: [core_api, gtk],
  include_directories: include_directories('.'),
)
pkg.generate(
  gtk_library,
  filebase: 'majoris-image-gtk4-1',
  version: abi_library_version,
  name: 'Majoris Image GTK4',
  description: 'Reusable GTK4 image view, crop and canvas controls',
  subdirs: 'majoris-image-gtk4-1',
  requires: ['majoris-image-1', 'gtk4'],
)
install_data('majoris-image-gtk4-1.deps', install_dir: get_option('datadir') / 'vala/vapi')

thumbnailer = executable(
  'majoris-image-thumbnailer',
  'main.vala',
  dependencies: core_api,
  vala_args: ['--pkg=posix'],
  install: true,
  install_dir: get_option('libexecdir'),
)
thumbnail_mime_generator = executable(
  'majoris-image-thumbnail-types',
  'mime-registration.vala',
  '../../src/core/decoding/decoder-catalog.vala',
  '../../src/core/decoding/decoder-types.vala',
  '../../src/core/image-error.vala',
  '../../native/glycin-discovery.c',
  dependencies: [gio, gee, json],
  link_with: native_bridge,
  include_directories: include_directories('../../native'),
  vala_args: [
    '--vapidir=' + meson.project_source_root() / 'vapi',
    '--pkg=image-registration',
    '--pkg=image-vips',
  ] + (glycin.found() ? ['--define=HAVE_GLYCIN'] : []),
  install: true,
  install_dir: get_option('libexecdir'),
)
thumbnail_registration = custom_target(
  'majoris-image.thumbnailer',
  input: 'majoris-image.thumbnailer.in',
  output: 'majoris-image.thumbnailer',
  command: [
    thumbnail_mime_generator,
    '@INPUT@',
    '@OUTPUT@',
    get_option('prefix') / get_option('libexecdir') / 'majoris-image-thumbnailer',
    'baseline',
  ],
  install: true,
  install_dir: get_option('datadir') / 'thumbnailers',
  build_by_default: true,
)

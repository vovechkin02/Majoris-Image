thumbnailer = executable(
  'majoris-image-thumbnailer',
  'main.vala',
  dependencies: core_api,
  vala_args: ['--pkg=posix'],
  install: true,
  install_dir: get_option('libexecdir'),
)
thumbnail_type_sources = []
thumbnail_fs = import('fs')
foreach name : [
  'decoding/decoder-catalog.vala',
  'decoding/decoder-types.vala',
  'decoding/glycin-discovery.vala',
  'image-error.vala',
]
  thumbnail_type_sources += configure_file(
    input: '../core' / name,
    output: thumbnail_fs.name(name),
    copy: true,
  )
endforeach
thumbnail_mime_generator = executable(
  'majoris-image-thumbnail-types',
  'mime-registration.vala',
  thumbnail_type_sources,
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

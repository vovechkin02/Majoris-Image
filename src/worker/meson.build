gexiv = dependency('gexiv2')
native_vala_flags = [
  '--define=WORKER_PROCESS',
  '--define=RENDER_OPTIONS_DEFAULT_CHECK',
  '--vapidir=' + meson.project_source_root() / 'vapi',
  '--pkg=image-native',
  '--pkg=image-vips',
]
worker_sources = files(
  'animation-writer.vala',
  'apng-range-writer.vala',
  'color-adjustments.vala',
  'export-engine.vala',
  'fallback-metadata.vala',
  'lossless-jpeg.vala',
  'float-ops.vala',
  'image-inspector.vala',
  'image-processor.vala',
  'loader-policy.vala',
  'metadata-reader.vala',
  'tone-adjustments.vala',
  'tone-mapper.vala',
  'worker-dispatcher.vala',
)

if get_option('worker_profiling')
  native_vala_flags += ['--define=WORKER_PROFILING']
endif

lossless_jpeg = static_library('majoris-image-lossless-jpeg', 'lossless-jpeg.c',
  dependencies: [gio, turbojpeg],
)

worker = executable(
  'majoris-image-worker',
  'main.vala',
  worker_sources,
  worker_contract,
  dependencies: [gio, json, gexiv],
  # Link the codec archive without passing its C-only packages to valac.
  link_with: [native_bridge, lossless_jpeg],
  include_directories: include_directories('../../native', '.'),
  vala_args: native_vala_flags,
  install: true,
  install_dir: get_option('libexecdir'),
)


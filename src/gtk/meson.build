# Generate only the standard Wayland color-management client bindings; GTK owns rendering.
wayland_dep = dependency('wayland-client')
protocol_dep = dependency('wayland-protocols', version: '>=1.41')
scanner = find_program('wayland-scanner', required: true)
color_xml = protocol_dep.get_variable(pkgconfig: 'pkgdatadir') / 'staging/color-management/color-management-v1.xml'
color_header = custom_target('image-color-protocol-header', input: color_xml,
  output: 'image-color-protocol.h', command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
color_code = custom_target('image-color-protocol-code', input: color_xml,
  output: 'image-color-protocol.c', command: [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
worker_config = configuration_data()
worker_config.set('WORKER_PATH', get_option('prefix') / get_option('libexecdir') /
  'majoris-image-decode')
worker_path_source = configure_file(
  input: '../core/worker-path.vala.in',
  output: 'worker-path.vala',
  configuration: worker_config,
)
image_sources = files(
  '../core/image-info.vala',
  '../core/image-loader.vala',
  '../core/input-memory.c',
  'image-view.vala',
  'request-task.c',
  'preparation-admission.c',
  'texture-color.c',
  'tone-map.c',
  'output-feedback.c',
)
image_sources += [worker_path_source, color_header, color_code]

# Native tests use the production build-tree library and isolated test homes.
type_test = executable(
  'test-type-registration',
  'test-type-registration.vala',
  dependencies: image_dep,
)
view_test = executable(
  'test-image-view',
  'test-image-view.vala',
  dependencies: image_dep,
)
isolated_runner = files('support/run_isolated.py')
test('ImageView type registration', python,
  args: isolated_runner + [type_test], suite: 'unit', timeout: 75)
test('ImageView construction and GtkBuilder', python,
  args: isolated_runner + [view_test], suite: 'integration', timeout: 75)
test(
  'Source declaration documentation',
  python,
  args: isolated_runner + [python.full_path()] + files('../tools/check_documentation.py') +
    [meson.project_source_root()],
  suite: 'unit',
  timeout: 75,
)
test(
  'Documentation checker regression',
  python,
  args: isolated_runner + [python.full_path()] + files('test_documentation.py'),
  suite: 'unit',
  timeout: 75,
)
test(
  'Foundation qualification regression',
  python,
  args: isolated_runner + [python.full_path()] + files('test_qualification.py'),
  suite: 'unit',
  timeout: 75,
)
test(
  'Fixture catalog integrity and oracle regression',
  python,
  args: isolated_runner + [python.full_path()] + files('unit/test_fixtures.py'),
  suite: 'unit',
  timeout: 75,
)

fixture_root = meson.current_source_dir() / 'fixtures'
loading_test = executable(
  'test-image-loading',
  'integration/test-image-loading.vala',
  'integration/test-color-texture.c',
  image_sources,
  dependencies: image_deps + [math_dep, wayland_dep],
  include_directories: include_directories('../src/gtk', '../src/core', 'integration'),
  vala_args: ['--define=IMAGEVIEW_TEST'],
  c_args: ['-DIMAGEVIEW_TEST'],
)
orientation_test = executable('test-orientation', 'unit/test-orientation.c',
  '../src/worker/orientation.c',
  include_directories: include_directories('../src/worker'),
  link_args: ['-Wl,--wrap=malloc'])
test('EXIF orientation pixel fidelity', python,
  args: isolated_runner + [orientation_test], suite: 'unit', timeout: 75)
encoded_input_test = executable('test-encoded-input', 'unit/test-encoded-input.c',
  '../src/worker/encoded-input.c',
  include_directories: include_directories('../src/worker'),
  link_args: ['-Wl,--wrap=malloc', '-Wl,--wrap=realloc', '-Wl,--wrap=free'])
test('Bounded encoded input allocation', python,
  args: isolated_runner + [encoded_input_test], suite: 'unit', timeout: 75)
input_memory_test = executable('test-input-memory', 'unit/test-input-memory.c',
  '../src/core/input-memory.c',
  include_directories: include_directories('../src/core'),
  dependencies: glib_dep,
  c_args: ['-DIMAGEVIEW_TEST'])
test('Host encoded input allocation and ownership', python,
  args: isolated_runner + [input_memory_test], suite: 'unit', timeout: 75)
request_task_test = executable('test-request-task', 'unit/test-request-task.c',
  '../src/gtk/request-task.c',
  include_directories: include_directories('../src/gtk'),
  dependencies: [glib_dep, gobject_dep, gio_dep])
test('ImageView async result identity', python,
  args: isolated_runner + [request_task_test], suite: 'unit', timeout: 75)
preparation_test = executable('test-preparation-admission', 'unit/test-preparation-admission.c',
  '../src/gtk/preparation-admission.c',
  include_directories: include_directories('../src/gtk'),
  dependencies: [glib_dep, gobject_dep, gio_dep], c_args: ['-DIMAGEVIEW_TEST'])
test('ImageView preparation admission notifications', python,
  args: isolated_runner + [preparation_test], suite: 'unit', timeout: 75)
test('Standard raster decoder pixels and rejection', python,
  args: isolated_runner + [python.full_path()] + files('unit/test_decode_worker.py') +
    [decode_worker, fixture_root], suite: 'unit', timeout: 75)
test('Legacy bitmap decoder pixels and rejection', python,
  args: isolated_runner + [python.full_path()] + files('unit/test_legacy_worker.py') +
    [decode_worker, fixture_root], suite: 'unit', timeout: 75)
find_program('astcenc', required: true)
find_program('toktx', required: true)
test('Texture and icon decoder pixels and rejection', python,
  args: isolated_runner + [python.full_path()] + files('unit/test_texture_worker.py') +
    [decode_worker, fixture_root], suite: 'unit', timeout: 180)
test('Additional still-image decoder pixels and rejection', python,
  args: isolated_runner + [python.full_path()] + files('unit/test_additional_worker.py') +
    [decode_worker, fixture_root],
  env: ['OMP_NUM_THREADS=1', 'RAYON_NUM_THREADS=1'], suite: 'unit', timeout: 75)
test('HDR and modern decoder pixels and rejection', python,
  args: isolated_runner + [python.full_path()] + files('unit/test_modern_worker.py') +
    [decode_worker, fixture_root / 'catalog.json'], suite: 'unit', timeout: 75)
test('ImageView isolated loading and rendering', python,
  args: isolated_runner + [loading_test, fixture_root],
  env: ['MAJORIS_IMAGE_TEST_WORKER=' + decode_worker.full_path()],
  depends: decode_worker,
  suite: 'integration', timeout: 75)
test('ImageView maximum raster sandbox rendering', python,
  args: isolated_runner + [loading_test, fixture_root, 'maximum-raster'],
  env: ['MAJORIS_IMAGE_TEST_WORKER=' + decode_worker.full_path()],
  depends: decode_worker,
  suite: 'integration', timeout: 75, is_parallel: false)
test('ImageView large HDR sandbox rendering', python,
  args: isolated_runner + [loading_test, fixture_root, 'large-hdr'],
  env: ['MAJORIS_IMAGE_TEST_WORKER=' + decode_worker.full_path()],
  depends: decode_worker, suite: 'integration', timeout: 120, is_parallel: false)
test('ImageView large HLG sandbox rendering', python,
  args: isolated_runner + [loading_test, fixture_root, 'large-hlg'],
  env: ['MAJORIS_IMAGE_TEST_WORKER=' + decode_worker.full_path()],
  depends: decode_worker, suite: 'integration', timeout: 120, is_parallel: false)
interaction_test = executable(
  'test-view-interactions',
  'integration/test-view-interactions.vala',
  image_sources,
  dependencies: image_deps + [math_dep, wayland_dep],
  include_directories: include_directories('../src/gtk', '../src/core'),
  vala_args: ['--define=IMAGEVIEW_TEST'],
  c_args: ['-DIMAGEVIEW_TEST'],
)
test('SVG raster resolution and limits', python,
  args: isolated_runner + [python.full_path()] + files('unit/test_vector_resolution.py') +
    [decode_worker], suite: 'unit', timeout: 75)
test('ImageView viewing interactions', python,
  args: isolated_runner + [interaction_test, fixture_root],
  env: ['MAJORIS_IMAGE_TEST_WORKER=' + decode_worker.full_path()],
  depends: decode_worker, suite: 'integration', timeout: 75)
test('ImageView sandbox failure is closed', python,
  args: isolated_runner + [loading_test, fixture_root, 'missing-worker'],
  env: ['MAJORIS_IMAGE_TEST_WORKER=' + (meson.current_build_dir() / 'absent-decoder')],
  depends: decode_worker,
  suite: 'integration', timeout: 75)
invalid_worker = executable('invalid-worker', 'integration/invalid-worker.c')
test('ImageView validates isolated worker response', python,
  args: isolated_runner + [loading_test, fixture_root, 'invalid-response'],
  env: ['MAJORIS_IMAGE_TEST_WORKER=' + invalid_worker.full_path()],
  depends: invalid_worker,
  suite: 'integration', timeout: 75)
test('ImageView selection cancellation and deadline', python,
  args: isolated_runner + [loading_test, fixture_root, 'selection-deadline'],
  env: ['MAJORIS_IMAGE_TEST_WORKER=' + invalid_worker.full_path()],
  depends: invalid_worker,
  suite: 'integration', timeout: 75)

# Source color conversion and the bounded SDR shoulder use independent oracles.
avif_gainmap_generator = executable('make-avif-gainmap', 'support/make_avif_gainmap.c',
  dependencies: avif_dep)
heif_gainmap16_generator = executable('make-heif-gainmap16', 'support/make_heif_gainmap16.c',
  dependencies: heif_dep)
heif_gainmap_generator = executable('make-heif-gainmap', 'support/make_heif_gainmap.c',
  dependencies: uhdr_dep)
test('Source color and gain map fidelity', python,
  args: isolated_runner + [python.full_path()] + files('unit/test_color_worker.py') +
    [decode_worker, fixture_root, avif_gainmap_generator, heif_gainmap16_generator,
     heif_gainmap_generator, loading_test],
  env: ['MAJORIS_IMAGE_TEST_WORKER=' + decode_worker.full_path()],
  suite: 'unit', timeout: 180)
tone_test = executable('test-tone-map', 'unit/test-tone-map.c', '../src/gtk/tone-map.c',
  include_directories: include_directories('../src/gtk'), dependencies: [glib_dep, math_dep])
test('SDR fallback numerical fidelity', python,
  args: isolated_runner + [tone_test], suite: 'unit', timeout: 75)

subdir('performance')

# Independent test-only encoder for indexed JPEG XL animation fidelity.
jxl_animation_generator = executable('make-jxl-animation', 'support/make_jxl_animation.c',
  dependencies: [jxl_dep, lcms_dep])
test('Indexed images and animation fidelity', python,
  args: isolated_runner + [python.full_path()] + files('unit/test_sequence_worker.py') +
    [decode_worker, fixture_root, jxl_animation_generator, avif_animation_generator],
  suite: 'unit', timeout: 180)
test('Worker resource and performance qualification', python,
  args: isolated_runner + [python.full_path()] + files('unit/test_resource_worker.py') +
    [decode_worker, fixture_root], suite: 'unit', timeout: 180, is_parallel: false)


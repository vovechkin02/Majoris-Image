mutable_pixel_test = executable(
  'test-mutable-pixel-buffer',
  'test-mutable-pixel-buffer.vala',
  dependencies: [core_api, math],
)
test('Mutable pixel storage and snapshots', mutable_pixel_test, suite: 'integration')

raster_worker_check = files('../support/verify_raster_worker.py')
mutable_measurement_source = configure_file(
  input: '../support/raster-measurement.vala',
  output: 'mutable-raster-measurement.vala',
  copy: true,
)
large_mutable_test = executable(
  'test-large-mutable-pixels',
  ['test-large-mutable-pixels.vala', mutable_measurement_source],
  dependencies: [core_api, math],
)
test(
  'Large mutable raster import and export',
  python,
  suite: 'integration',
  args: isolated + [python.full_path()] + raster_worker_check + [large_mutable_test],
  depends: worker,
  env: worker_env,
  timeout: 300,
)

benchmark(
  'Large mutable raster import and export performance',
  python,
  suite: 'performance',
  args: isolated + ['--repeat', '3', python.full_path()] + raster_worker_check + [large_mutable_test],
  depends: worker,
  env: worker_env,
  timeout: 1050,
)

decoder_test = executable(
  'test-decoders', 'test-decoder-selection.vala', dependencies: [private_core_api, gexiv, json],
)
headless = executable('test-headless', 'test-core-api.vala', dependencies: [private_core_api, json, math])
encoder_catalog_test = executable(
  'test-encoder-catalog',
  'test-encoder-catalog.vala',
  dependencies: [private_core_api, json],
)
test(
  'Installed encoder catalog and option validation',
  python,
  suite: 'integration',
  args: isolated + [
    encoder_catalog_test,
    uhdr.found() ? 'enabled' : 'disabled',
    ultra_containers ? 'enabled' : 'disabled',
    avif_sequence.found() ? 'enabled' : 'disabled',
    heif_sequence ? 'enabled' : 'disabled',
    jxl_gain_map ? 'enabled' : 'disabled',
  ],
  depends: [worker],
  env: worker_env,
  timeout: 30,
)
cross_format_test = executable(
  'test-cross-format-export',
  'test-cross-format-export.vala',
  dependencies: [private_core_api, json],
)
test(
  'Full-resolution cross-format export',
  python,
  suite: 'integration',
  args: isolated + [
    cross_format_test,
    navigation_jpeg_fixture,
  ],
  depends: [worker, fixtures],
  env: worker_env,
  timeout: 180,
)
consumer_matrix_test = executable(
  'test-consumer-conversion-matrix',
  'test-consumer-conversion-matrix.vala',
  dependencies: [core_api, json, math],
)
test(
  'Consumer codec conversion matrix',
  python,
  suite: 'integration',
  args: isolated + [consumer_matrix_test, uhdr.found() ? 'enabled' : 'disabled'],
  depends: worker,
  env: worker_env,
  timeout: 1200,
)
crop_geometry_test = executable(
  'test-crop-geometry', 'test-crop-geometry.vala', dependencies: private_core_api,
)
test(
  'Original-resolution crop and geometry fidelity',
  python,
  suite: 'integration',
  args: isolated + [crop_geometry_test, extra_formats[2]],
  depends: [worker, extra_formats],
  env: worker_env,
  timeout: 180,
)
specialist_public = executable(
  'test-specialist-public', 'test-specialist-public.vala', dependencies: private_core_api,
)
test(
  'Specialist JPEG and Basis public round trips',
  python,
  suite: 'integration',
  args: isolated + [specialist_public, fixture_dir / 'named-planes.tiff'],
  depends: worker,
  env: worker_env,
  timeout: 120,
)
# Reuse the installed-consumer scenario in the build tree as well.
if uhdr.found()
  gainmap_public = executable(
    'test-public-gainmap', installed_gainmap_source, dependencies: core_api,
  )
  test(
    'Ultra HDR public gain-map round trip',
    python,
    suite: 'integration',
    args: isolated + [
      gainmap_public,
      fixture_dir / 'avif-hdr-sequence.avif',
      '@TEST_ROOT@/gainmap.jpg',
    ],
    depends: worker,
    env: worker_env,
    timeout: 60,
  )
endif
test(
  'Headless Core API',
  python,
  suite: 'integration',
  args: isolated + [headless, fixture_dir, large_tiff_fixture],
  depends: [worker, fixtures],
  env: worker_env,
  timeout: 180,
)
test(
  'Decoder selection and composited APNG frames',
  python,
  suite: 'integration',
  args: isolated + [
    decoder_test,
    fallback_qoi_fixture,
    partial_apng_fixture,
    get_option('glycin').enabled() ? 'enabled' : 'optional',
    worker_fault.full_path(),
    fixture_dir / 'avif-sequence.avif',
    avif_sequence.found() ? 'avif' : 'optional',
    heif_sequence ? fixture_dir / 'heic-sequence.heic' : '',
    fixture_dir / 'avif-hdr-sequence.avif',
    thumbnail_registration,
  ],
  depends: [worker, worker_fault, extra_formats, fixtures],
  env: worker_env,
  timeout: 180,
)
test(
  'Desktop thumbnail registration and output',
  python,
  suite: 'integration',
  args: isolated + [
    python.full_path(),
    files('thumbnail_registration.py'),
    thumbnailer,
    thumbnail_registration,
    fixture_dir,
    fixture_build_dir,
    thumbnail_mime_generator,
    meson.project_source_root() / 'src/thumbnail/majoris-image.thumbnailer.in',
    glycin.found() ? 'glycin' : 'native',
  ],
  depends: [worker, thumbnailer, thumbnail_registration, fixtures, extra_formats],
  env: worker_env,
  timeout: 30,
)
if get_option('image_corpus') != ''
  external_image_test = executable(
    'test-external-image', 'test-external-image.vala', dependencies: [core_api, math],
  )
  test(
    'Real-world still-image fidelity',
    python,
    suite: 'interoperability',
    args: [
      meson.project_source_root() / 'tests/release/verify_image_corpus.py',
      get_option('image_corpus'), external_image_test,
    ],
    depends: worker,
    env: worker_env,
    timeout: 1800,
  )
endif
if get_option('raw_fixtures') != ''
  raw_samples = executable(
    'test-raw-samples',
    'test-raw-qualification.vala',
    dependencies: [core_api, json, math],
  )
  test(
    'Real-camera RAW decoding',
    python,
    suite: 'interoperability',
    args: isolated + [
      raw_samples,
      get_option('raw_fixtures'),
      fixture_dir / 'raw-qualification.tsv',
    ],
    depends: worker,
    env: worker_env,
    timeout: 600,
  )
else
  test(
    'Real-camera RAW decoding',
    python,
    suite: 'interoperability',
    args: [
      '-c',
      'print("External RAW fixtures require -Draw_fixtures=/path"); raise SystemExit(77)',
    ],
  )
endif

if get_option('gtk')
  xvfb = find_program('xvfb-run', required: false)
  xtst = dependency('xtst', required: false)
  x11 = dependency('x11', required: false)
  gtk_x11 = dependency('gtk4-x11', required: false)
  if xvfb.found() and xtst.found() and x11.found() and gtk_x11.found()
    interaction = executable(
      'test-widget-interaction',
      'test-widget-interaction.c',
      dependencies: [gtk_api, gtk_x11, xtst, x11],
    )
    foreach scale : ['1', '2']
      input_env = environment({'GDK_BACKEND': 'x11', 'GDK_SCALE': scale, 'GTK_A11Y': 'test'})
      test(
        'GTK input and accessibility at scale ' + scale,
        python,
        suite: 'integration',
        args: isolated + [xvfb.full_path(), '-a', '-s', '-screen 0 1920x1200x24', interaction],
        env: input_env,
        timeout: 30,
      )
    endforeach
  endif
  tile_source = configure_file(
    input: '../../src/gtk/tile-cache.vala',
    output: 'tile-cache-impl.vala',
    copy: true,
  )
  viewport_source = configure_file(
    input: '../../src/gtk/viewport-transform.vala',
    output: 'viewport-transform-impl.vala',
    copy: true,
  )
  tile_texture_source = configure_file(
    input: '../../src/gtk/presentation-texture.vala',
    output: 'presentation-texture-impl.vala',
    copy: true,
  )
  tile_policy_source = configure_file(
    input: '../../src/gtk/presentation.vala',
    output: 'tile-presentation-policy-impl.vala',
    copy: true,
  )
  tile_test = executable(
    'test-tile-coverage',
    ['test-tile-coverage.vala', tile_source, tile_texture_source, tile_policy_source, viewport_source],
    dependencies: [gtk_api, gee, math],
    include_directories: include_directories('../../src/gtk'),
  )
  test(
    'Viewport tile coverage and cancellation',
    python,
    suite: 'integration',
    args: isolated + [tile_test, large_tiff_fixture, fixture_dir / 'multipart.exr'],
    depends: [worker, fixtures],
    env: worker_env,
    timeout: 45,
  )
  viewer_test = executable('test-image-view', 'test-image-view.vala', dependencies: gtk_api)
  viewer_args = [fixture_dir, still_webp_fixture, animated_gif_fixture, animated_webp_fixture]
  if avif_sequence.found()
    viewer_args += [fixture_dir / 'avif-sequence.avif', fixture_dir / 'avif-hdr-sequence.avif']
  endif
  if heif_sequence
    viewer_args += [fixture_dir / 'heic-sequence.heic']
  endif
  if glycin.found()
    viewer_args += [partial_apng_fixture, wide_apng_fixture]
  endif
  workflow_sequences = []
  if avif_sequence.found()
    workflow_sequences += [fixture_dir / 'avif-sequence.avif']
  endif
  if heif_sequence
    workflow_sequences += [fixture_dir / 'heic-sequence.heic']
  endif
  raw_preview_fixture = ''
  if get_option('raw_fixtures') != '' and fs.is_file(get_option('raw_fixtures') / '350D.CR2')
    raw_preview_fixture = get_option('raw_fixtures') / '350D.CR2'
  endif
  files_args = [
    fixture_dir / 'rgb16.png',
    fixture_dir / 'multipart.exr',
    raw_preview_fixture,
    large_tiff_fixture,
    profiled_png_fixture,
  ] + workflow_sequences
  photos_args = [
    large_tiff_fixture,
    fixture_dir / 'multipart.exr',
    '@TEST_ROOT@/photos-export.png',
    raw_preview_fixture,
    profiled_png_fixture,
    navigation_jpeg_fixture,
  ] + workflow_sequences
  photos_args += [fallback_qoi_fixture]
  display = xvfb.found() ? [xvfb.full_path(), '-a'] : []
  canvas_measurement_source = configure_file(
    input: '../support/raster-measurement.vala',
    output: 'canvas-raster-measurement.vala',
    copy: true,
  )
  canvas_test = executable(
    'test-image-canvas',
    ['test-image-canvas.vala', canvas_measurement_source],
    dependencies: [gtk_api, math],
  )
  test(
    'GTK canvas pixel presentation and lifecycle',
    python,
    suite: 'integration',
    args: isolated + display + [canvas_test],
    env: worker_env,
    timeout: 45,
  )
  benchmark(
    'GTK large mutable canvas presentation performance',
    python,
    suite: 'performance',
    args: isolated + ['--repeat', '3'] + display + [canvas_test],
    env: worker_env,
    timeout: 180,
  )
  test(
    'Files public preview workflow',
    python,
    suite: 'integration',
    args: isolated + display + [files_preview] + files_args,
    depends: [worker, fixtures, files_preview],
    env: worker_env,
    timeout: 90,
  )
  test(
    'Photos public full-quality workflow',
    python,
    suite: 'integration',
    args: isolated + display + [photos_viewer] + photos_args,
    depends: [worker, fixtures, extra_formats, photos_viewer],
    env: worker_env,
    timeout: 90,
  )
  test(
    'GtkBuilder view loading',
    python,
    suite: 'integration',
    args: isolated + display + [builder_example, fixture_dir / 'rgb16.png'],
    depends: worker,
    env: worker_env,
  )
  installed_viewer = executable('test-public-viewer', installed_viewer_source, dependencies: gtk_api)
  installed_workflow_source = configure_file(
    input: '../release/test-installed-workflow.vala',
    output: 'test-installed-workflow.vala',
    copy: true,
  )
  installed_workflow = executable(
    'test-public-workflow', installed_workflow_source, dependencies: [gtk_api, math],
  )
  test(
    'Consumer HDR crop and selected-frame export',
    python,
    suite: 'integration',
    args: isolated + display + [
      installed_workflow, fixture_dir / 'rgb16.png', hdr_delta_apng_fixture,
    ],
    depends: [worker, extra_formats],
    env: worker_env,
    timeout: 180,
  )
  test(
    'GTK viewer readiness and load errors',
    python,
    suite: 'integration',
    args: isolated + display + [
      installed_viewer,
      fixture_dir / 'rgb16.png',
      fixture_dir / 'corrupt.bin',
    ],
    depends: worker,
    env: worker_env,
    timeout: 30,
  )
  test(
    'GTK view lifecycle and navigation',
    python,
    suite: 'integration',
    args: isolated + display + [viewer_test] + viewer_args,
    depends: [worker, fixtures, extra_formats],
    env: worker_env,
    timeout: 150,
  )
  if get_option('wayland_tests')
    wayland_env = environment(
      {
        'MAJORIS_IMAGE_WORKER': worker.full_path(),
        'G_DEBUG': 'fatal-criticals',
        'GDK_BACKEND': 'wayland',
        'GDK_DEBUG': 'color-mgmt',
      },
    )
    test(
      'Wayland view lifecycle',
      python,
      suite: 'platform',
      args: isolated + [viewer_test] + viewer_args,
      depends: [worker, fixtures, extra_formats],
      env: wayland_env,
      timeout: 150,
    )
  endif
  if get_option('extended_tests')
    test(
      'GTK lifecycle stress',
      python,
      suite: 'extended',
      args: isolated + ['--repeat', '3'] + display + [viewer_test] + viewer_args,
      depends: [worker, fixtures, extra_formats],
      env: worker_env,
      timeout: 450,
    )
    test(
      'Complete 8K tile coverage',
      python,
      suite: 'extended',
      args: isolated + [tile_test, large_tiff_fixture, fixture_dir / 'multipart.exr', '--complete'],
      depends: [worker, fixtures],
      env: worker_env,
      timeout: 180,
    )
  endif
endif

editable_metadata_test = executable(
  'test-editable-metadata', 'test-editable-metadata.vala',
  dependencies: [core_api, gexiv, json, math],
)
test('Editable metadata retention through public conversion', python, suite: 'integration',
  args: isolated + [editable_metadata_test], depends: worker, env: worker_env, timeout: 90)

lossless_jpeg_test = executable('test-lossless-jpeg', 'test-lossless-jpeg.vala', dependencies: [private_core_api, gexiv])
test('Lossless JPEG public export', python, suite: 'integration',
  args: isolated + [lossless_jpeg_test, fixture_dir], depends: worker, env: worker_env, timeout: 90)

# Exercise the typed Vala binding itself, not a duplicate test-only adapter.
typed_component_test = executable(
  'test-typed-component',
  'test-typed-component.vala',
  dependencies: core_api,
)
test(
  'Typed image conversion and thumbnail component',
  python,
  suite: 'integration',
  args: isolated + [typed_component_test, navigation_jpeg_fixture],
  depends: [worker, fixtures],
  env: worker_env,
  timeout: 120,
)

test(
  'Final publication evidence policy',
  python,
  args: [meson.project_source_root() / 'tests/release/test_publication.py'],
  suite: 'unit',
)
test(
  'Actual application and physical display evidence policy',
  python,
  args: [meson.project_source_root() / 'tests/release/test_target_qualification.py'],
  suite: 'unit',
)
test(
  'Clean source and package qualification policy',
  python,
  args: [meson.project_source_root() / 'tests/release/test_source_release.py'],
  suite: 'unit',
)
test(
  'Release qualification evidence policy',
  python,
  args: [meson.project_source_root() / 'tests/release/test_qualification_evidence.py'],
  suite: 'unit',
)
test(
  'Real-world corpus preflight policy',
  python,
  args: [meson.project_source_root() / 'tests/release/test_image_corpus.py'],
  suite: 'unit',
)

scheduler_source = configure_file(
  input: '../../src/core/execution/job-scheduler.vala',
  output: 'job-scheduler-impl.vala',
  copy: true,
)

decoder_policy_test_source = configure_file(
  input: '../../src/core/decoding/decoder-policy.vala',
  output: 'decoder-policy-test-impl.vala',
  copy: true,
)
decoder_timing_test_source = configure_file(
  input: '../../src/core/decoding/decoder-timing.vala',
  output: 'decoder-timing-test-impl.vala',
  copy: true,
)
decoder_policy_test = executable(
  'test-decoder-policy',
  ['test-decoder-policy.vala', decoder_policy_test_source, decoder_timing_test_source],
  dependencies: gio,
)
test('Private decoder routing compatibility', decoder_policy_test, suite: 'unit')

glycin_discovery_source = configure_file(
  input: '../../src/core/decoding/glycin-discovery.vala',
  output: 'glycin-discovery-impl.vala',
  copy: true,
)
glycin_discovery_test = executable(
  'test-glycin-discovery',
  ['test-glycin-discovery.vala', glycin_discovery_source],
  dependencies: [gio, gee],
)
test('Glycin loader discovery and precedence', glycin_discovery_test, suite: 'unit')

# Compile the production precision policy directly to exercise missing and
# conflicting worker/animation metadata without depending on installed Glycin.
source_precision_test_source = configure_file(
  input: '../../src/core/decoding/source-precision.vala',
  output: 'source-precision-impl.vala',
  copy: true,
)
render_error_source = configure_file(
  input: '../../src/core/image-error.vala',
  output: 'image-error-impl.vala',
  copy: true,
)
source_precision_test = executable(
  'test-source-precision',
  ['test-source-precision.vala', source_precision_test_source, render_error_source],
  dependencies: gio,
)
test('Glycin source precision reconciliation', source_precision_test, suite: 'unit')

hdr_representations_test = executable(
  'test-hdr-representations',
  ['test-hdr-representations.c', '../../native/hdr-transfer.c', '../../native/gain-map.c'],
  include_directories: include_directories('../../native'),
  dependencies: math,
  c_args: ['-DIMAGE_CODEC_TEST_FIXTURES=1'],
)
test('HDR display and ISO gain-map references', hdr_representations_test, suite: 'unit')

hdr_presentation_test = executable(
  'test-hdr-presentation',
  ['test-hdr-presentation.c', '../../src/gtk/hdr-presentation.c', '../../native/hdr-transfer.c'],
  include_directories: include_directories('../../native', '../../src/gtk'),
  dependencies: math,
)
test('HDR and wide-gamut presentation references', hdr_presentation_test, suite: 'unit')

tone_map_test = executable(
  'test-tone-map',
  'test-tone-map.c',
  dependencies: native_api,
)
test('Shared worker SDR tone mapping', tone_map_test, suite: 'unit')

custom_pair_fixtures = [
  meson.project_source_root() / 'tests/fixtures/custom-rgb-gamma.icc',
  meson.project_source_root() / 'tests/fixtures/custom-rgb-pq.icc',
  meson.project_source_root() / 'tests/fixtures/custom-rgb-hlg.icc',
]
hdr_icc_pair_test = executable(
  'test-hdr-icc-pair',
  ['test-hdr-icc-pair.c', '../../native/hdr-icc-pair.c', '../../native/hdr-icc-matrix.c',
   '../../native/hdr-transfer.c', '../../native/gain-map.c'],
  include_directories: include_directories('../../native'),
  dependencies: [math, gio],
  c_args: ['-DIMAGE_CODEC_TEST_FIXTURES=1'],
)
test('Custom ICC gain-map SDR PQ and HLG endpoints', hdr_icc_pair_test,
  args: custom_pair_fixtures, suite: 'unit')

png_gain_map_test = executable(
  'test-png-gain-map',
  'test-png-gain-map.c',
  dependencies: native_fixture_api,
)
test('PNG ISO gain-map carrier round trips', png_gain_map_test,
  args: custom_pair_fixtures, suite: 'unit')

hdr_icc_mpe_test = executable(
  'test-hdr-icc-mpe',
  ['test-hdr-icc-mpe.c', '../../native/hdr-icc-device.c',
   '../../native/hdr-icc-mpe.c', '../../native/hdr-icc-pcs.c'],
  include_directories: include_directories('../../native'),
  dependencies: [math, gio],
)
test('Bounded ICC curve and calculator validation', hdr_icc_mpe_test, suite: 'unit')

hdr_icc_multiplex_test = executable(
  'test-hdr-icc-multiplex',
  ['test-hdr-icc-multiplex.c', '../../native/hdr-icc-device.c',
   '../../native/hdr-icc-multiplex.c',
   '../../native/hdr-icc-mpe.c', '../../native/hdr-icc-pcs.c', '../../native/material-tiff.c'],
  include_directories: include_directories('../../native'),
  dependencies: [math, gio, dependency('libtiff-4', version: '>=4.5')],
)
test('ICC.2 material channel composition', hdr_icc_multiplex_test, suite: 'unit')

hdr_icc_multiplex_cmm_test = executable(
  'test-hdr-icc-multiplex-cmm',
  'test-hdr-icc-multiplex.c',
  dependencies: native_api,
  c_args: native_c_args + ['-DIMAGE_TEST_MCS_CMM=1'],
)
test('ICC.2 material visualization execution', hdr_icc_multiplex_cmm_test, suite: 'unit')

hdr_icc_matrix_test = executable(
  'test-hdr-icc-matrix',
  ['test-hdr-icc-matrix.c', '../../native/hdr-icc-matrix.c'],
  include_directories: include_directories('../../native'),
  dependencies: math,
)
test('HDR ICC matrix colorants and malformed profiles', hdr_icc_matrix_test, suite: 'unit')

hdr_icc_metadata_test = executable(
  'test-hdr-icc-metadata',
  'test-hdr-icc-metadata.c',
  dependencies: native_api,
)
test('Registered ICC HDR metadata and independent TIFF pages', hdr_icc_metadata_test,
  args: [meson.project_source_root() / 'tests/fixtures/rec2020-pq-icc-metadata.icc'],
  suite: 'unit')

hdr_icc_transform_test = executable(
  'test-hdr-icc-transform',
  'test-hdr-icc-transform.c',
  dependencies: native_fixture_api,
  c_args: native_c_args,
)
test('HDR ICC.1 colorimetric LUT contracts', hdr_icc_transform_test, args: ['icc1'], suite: 'unit')
test('Conventional CICP primaries retain HDR ICC LUT processing', hdr_icc_transform_test,
  args: ['icc1-conventional'], suite: 'unit')
test('Reversible ICC.1 LUT gain-map authoring', hdr_icc_transform_test,
  args: ['icc1-inverse'], suite: 'unit')
test('HDR ICC.2 execution contracts', hdr_icc_transform_test, args: ['icc2'], suite: 'unit')
test('HDR ICC.2 curve execution', hdr_icc_transform_test, args: ['icc2-curves'], suite: 'unit')
test('HDR ICC.2 calculator execution', hdr_icc_transform_test,
  args: ['icc2-calculator'], suite: 'unit')
test('HDR ICC.2 calculator environment execution', hdr_icc_transform_test,
  args: ['icc2-environment'], suite: 'unit')
test('HDR ICC.2 spectral execution', hdr_icc_transform_test,
  args: ['icc2-spectral'], suite: 'unit')
test('HDR ICC.2 rectangular nonlinear execution', hdr_icc_transform_test,
  args: ['icc2-rectangular'], suite: 'unit')

icc_decode_budget_test = executable(
  'test-icc-decode-budget',
  ['test-icc-decode-budget.c', '../../native/icc-decode-budget.c'],
  include_directories: include_directories('../../native'),
  dependencies: gio,
)
test('ICC decoder allocation budget', icc_decode_budget_test, suite: 'unit')

jxl_gain_box_test = executable(
  'test-jxl-gain-box',
  ['test-jxl-gain-box.c', '../../native/jxl-gain-box.c'],
  include_directories: include_directories('../../native'),
  dependencies: [gio, dependency('libbrotlidec'), dependency('libbrotlienc')],
)
test('JPEG XL gain-box framing and expansion budget', jxl_gain_box_test, suite: 'unit')

hdr_sequence_metadata_test = executable(
  'test-hdr-sequence-metadata',
  'test-hdr-sequence-metadata.c',
  dependencies: native_api,
  c_args: native_c_args,
)
test('PQ and HLG sequence static metadata round trip', hdr_sequence_metadata_test, suite: 'unit')

jxl_gain_map_test = executable(
  'test-jxl-gain-map',
  'test-jxl-gain-map.c',
  dependencies: native_fixture_api,
  c_args: native_c_args,
)
test('JPEG XL gain-map raster round trip', jxl_gain_map_test,
  env: ['IMAGE_TEST_FIXTURE_DIR=' + (meson.project_source_root() / 'tests/fixtures')],
  suite: 'unit')

heif_hdr_metadata_test = executable(
  'test-heif-hdr-metadata',
  'test-heif-hdr-metadata.c',
  dependencies: native_api,
)
test('HEIF HDR metadata conversion and attachment', heif_hdr_metadata_test, suite: 'unit')

heif_sequence_metadata_test = executable(
  'test-heif-sequence-metadata',
  ['test-heif-sequence-metadata.c', '../../native/heif-sequence-metadata.c',
   '../../native/hdr-metadata.c'],
  include_directories: include_directories('../../native'),
  dependencies: [gio, math, dependency('libpng'), dependency('zlib')],
)
test('HEIF independent sequence HDR sample descriptions', heif_sequence_metadata_test, suite: 'unit')

bmp_rle_test = executable(
  'test-bmp-rle',
  'test-bmp-rle.c',
  dependencies: native_api,
)
test('BMP RLE packet round trips', bmp_rle_test, suite: 'unit')

final_layout_test = executable(
  'test-final-layouts',
  'test-final-layouts.c',
  dependencies: native_api,
)
test('JPEG 2000 components, icon collections and HDR gray profiles', final_layout_test, suite: 'unit')

specialist_codec_test = executable(
  'test-specialist-codecs',
  'test-specialist-codecs.c',
  dependencies: native_api,
)
test('Specialist JPEG, Basis and OpenEXR layouts', specialist_codec_test, suite: 'unit')

advanced_texture_test = executable(
  'test-advanced-texture',
  'test-advanced-texture.c',
  dependencies: native_api,
)
test('Advanced float and BPTC texture profiles', advanced_texture_test, suite: 'unit')

astc_hdr_texture_test = executable(
  'test-astc-hdr-texture',
  'test-astc-hdr-texture.c',
  dependencies: native_api,
)
test('HDR ASTC KTX2 texture profiles', astc_hdr_texture_test, suite: 'unit')

ktx2_block_layout_test = executable(
  'test-ktx2-block-layout',
  'test-ktx2-block-layout.c',
  dependencies: native_api,
)
test('KTX2 block format and layer boundaries', ktx2_block_layout_test, suite: 'unit')

bc_data_texture_test = executable(
  'test-bc-data-textures',
  'test-bc-data-textures.c',
  dependencies: native_api,
)
test('BC4 and BC5 still and array round trips', bc_data_texture_test, suite: 'unit')

texture_layout_test = executable(
  'test-texture-layouts',
  'test-texture-layouts.c',
  dependencies: native_api,
)
test('Texture mip chains, cubemaps and signed data blocks', texture_layout_test, suite: 'unit')

texture_mip_decoding_test = executable(
  'test-texture-mip-decoding',
  'test-texture-mip-decoding.c',
  dependencies: native_api,
)
test('Existing texture mip chain decoding', texture_mip_decoding_test, suite: 'unit')

raster_sample_layout_test = executable(
  'test-raster-sample-layouts',
  'test-raster-sample-layouts.c',
  dependencies: native_api,
)
test('BMP and PAM sample layouts', raster_sample_layout_test, suite: 'unit')

texture_collection_test = executable(
  'test-texture-collection',
  'test-texture-collection.c',
  dependencies: native_api,
)
test('Texture layout collection assembly', texture_collection_test, suite: 'unit')

icns_indexed_test = executable(
  'test-icns-indexed',
  'test-icns-indexed.c',
  dependencies: native_api,
)
test('Classic indexed ICNS palette and mask round trips', icns_indexed_test, suite: 'unit')

precision_layout_test = executable(
  'test-precision-layouts',
  'test-precision-layouts.c',
  dependencies: native_api,
)
test('JPEG 2000 precision and TIFF sample layouts', precision_layout_test, suite: 'unit')

tiff_compression_test = executable(
  'test-tiff-compression',
  'test-tiff-compression.c',
  dependencies: native_api,
)
test('TIFF compression selection and lossless samples', tiff_compression_test, suite: 'unit')

tiff_layout_collection_test = executable(
  'test-tiff-layout-collection',
  'test-tiff-layout-collection.c',
  dependencies: native_api,
)
test('TIFF explicit collection layouts', tiff_layout_collection_test, suite: 'unit')

still_variants_test = executable(
  'test-still-variants',
  'test-still-variants.c',
  dependencies: native_api,
)
test('Still-image variant round trips and malformed framing', still_variants_test, suite: 'unit')

exr_tests = executable('test-exr', 'test-exr.cpp', dependencies: native_api)
color_tests = executable(
  'test-imaging',
  'test-imaging.c',
  dependencies: native_fixture_api,
  c_args: native_c_args,
)
png_test = executable(
  'test-thumbnail-png',
  'test-thumbnail-png.c',
  dependencies: [core_api, dependency('vips'), test_zlib],
)
scheduler_test = executable(
  'test-preview-scheduler',
  ['test-job-scheduler.vala', scheduler_source],
  dependencies: [gio, gee],
)

test('OpenEXR region decoding', python, args: isolated + [exr_tests], suite: 'unit')
test(
  'Native image processing references',
  python,
  args: isolated + [color_tests],
  suite: 'unit',
  timeout: 150,
)
test('Thumbnail PNG decoding and validation', png_test, suite: 'unit', timeout: 15)
test('Job scheduling and priorities', scheduler_test, suite: 'unit', timeout: 10)

worker_output_reader_test = executable(
  'test-worker-output-reader',
  ['test-worker-output-reader.c', '../../src/core/execution/worker-output-reader.c'],
  dependencies: core_api,
  link_args: [
    '-Wl,--wrap=open,--wrap=open64,--wrap=fstat,--wrap=fstat64',
    '-Wl,--wrap=read,--wrap=close,--wrap=g_try_malloc',
  ],
)
test('Bounded worker output validation', worker_output_reader_test, suite: 'unit', timeout: 15)

if get_option('gtk')
  policy_source = configure_file(
    input: '../../src/gtk/presentation.vala',
    output: 'presentation-policy-impl.vala',
    copy: true,
  )
  presentation_test = executable(
    'test-presentation-policy',
    ['test-presentation-policy.vala', policy_source],
    include_directories: include_directories('../../src/gtk'),
    dependencies: gtk_api,
  )
  texture_test = executable(
    'test-image-texture',
    'test-image-texture.c',
    include_directories: include_directories('../../src/gtk'),
    dependencies: gtk_api,
  )

  test('HDR presentation policy', presentation_test, suite: 'unit')
  test('GDK floating-point texture color state', texture_test, suite: 'unit')
endif

if glycin.found()
  glycin_pixels_test = executable(
    'test-glycin-pixels',
    ['test-glycin-pixels.c', '../../src/core/decoding/glycin-pixels.c'],
    include_directories: include_directories('../../native'),
    dependencies: [glycin, gio, math],
    link_args: [
      '-Wl,--wrap=gly_frame_get_width',
      '-Wl,--wrap=gly_frame_get_height',
      '-Wl,--wrap=gly_frame_get_stride',
      '-Wl,--wrap=gly_frame_get_memory_format',
      '-Wl,--wrap=gly_frame_get_buf_bytes',
      '-Wl,--wrap=g_cancellable_set_error_if_cancelled',
      '-Wl,--wrap=g_try_malloc_n',
    ],
  )
  test('Glycin frame layouts and resampling', glycin_pixels_test, suite: 'unit')
endif

render_options_source = configure_file(
  input: '../../src/core/render-options.vala',
  output: 'render-options-impl.vala',
  copy: true,
)
render_options_test = executable(
  'test-render-options',
  ['test-render-options.vala', render_options_source, render_error_source],
  dependencies: [gio, json, math],
  vala_args: ['--define=RENDER_OPTIONS_TEST'],
)
test('Render recipe copying and compatibility', render_options_test, suite: 'unit')

sniff_stream_source = configure_file(
  input: '../../src/core/decoding/source-sniff-stream.vala',
  output: 'source-sniff-stream-impl.vala',
  copy: true,
)
sniff_stream_test = executable(
  'test-source-sniff-stream',
  ['test-source-sniff-stream.vala', sniff_stream_source],
  dependencies: gio,
)
test('Source sniffing stream closure and error precedence', sniff_stream_test, suite: 'unit')
export_transfer_test = executable(
  'test-export-transfer',
  ['test-export-transfer.c', '../../src/core/export/export-transfer.c'],
  dependencies: core_api,
  link_args: [
    '-Wl,--wrap=read,--wrap=write,--wrap=fsync,--wrap=g_close,--wrap=renameat,--wrap=renameat2',
    '-Wl,--wrap=openat,--wrap=openat64,--wrap=fstat,--wrap=fstat64,--wrap=fchown,--wrap=fchmod',
    '-Wl,--wrap=stat,--wrap=stat64',
  ],
)
test('Encoded export transfer validation and publication', export_transfer_test, suite: 'unit')

metadata_carrier_test = executable(
  'test-metadata-carrier',
  ['test-metadata-carrier.c', '../../native/metadata-carrier.c', '../../native/metadata-heif.c'],
  include_directories: include_directories('../../native'),
  dependencies: [gio, dependency('zlib'), dependency('libheif')],
  c_args: ['-D_POSIX_C_SOURCE=200809L'],
)
test('Descriptive metadata carrier integrity', metadata_carrier_test, suite: 'unit')

apng_timing_test = executable(
  'test-apng-timing',
  ['test-apng-timing.c', '../../native/apng-timing.c'],
  include_directories: include_directories('../../native'),
  dependencies: test_zlib,
)
test('Bounded APNG container timing', apng_timing_test, suite: 'unit')

staged_input_test = executable(
  'test-staged-input',
  ['test-staged-input.c', '../../native/staged-input.c'],
  include_directories: include_directories('../../native'),
)
test('Shared binary fields and IAS1 staging', staged_input_test, suite: 'unit')

worker_operation_source = configure_file(
  input: '../../src/worker/worker-operation.vala',
  output: 'worker-operation.vala',
  copy: true,
)
worker_operation_test = executable(
  'test-worker-operation',
  ['test-worker-operation.vala', worker_operation_source],
  dependencies: gio,
)
test('Typed worker operation compatibility', worker_operation_test, suite: 'unit')

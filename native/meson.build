astcenc = c_compiler.find_library('astcenc', required: true)
if not meson.get_compiler('cpp').links(
  '''
  #define ASTCENC_DYNAMIC_LIBRARY 1
  #include <astcenc.h>
  int main() {
    astcenc_config config{};
    astcenc_context *context = nullptr;
    if (astcenc_config_init(ASTCENC_PRF_LDR_SRGB, 4, 4, 1,
                           ASTCENC_PRE_FAST, 0, &config) != ASTCENC_SUCCESS) return 1;
    return astcenc_context_alloc(&config, 1, &context);
  }
  ''',
  dependencies: astcenc,
  name: 'Required astcenc 5.2-compatible LDR codec API',
)
  error('The required ASTC codec API is unavailable')
endif
jxl = dependency('libjxl', version: '>=0.11')
turbojpeg = dependency('libturbojpeg', version: '>=3.1.2', required: true)
# libktx 4.4 uses the explicit ETC1S/UASTC parameter structure. Fail closed on an incompatible API.
ktx = c_compiler.find_library('ktx', required: true)
if not c_compiler.links(
  '''
  #include <ktx.h>
  int main(void) {
    ktxBasisParams params = {0};
    params.structSize = sizeof(params);
    params.uastc = true;
    params.compressionLevel = KTX_ETC1S_DEFAULT_COMPRESSION_LEVEL;
    return ktxTexture2_CompressBasisEx(0, &params) + ktxTexture2_DeflateZstd(0, 3);
  }
  ''',
  dependencies: ktx,
  name: 'Required libktx 4.4 ETC1S/UASTC API',
)
  error('The required libktx 4.4 Basis encoder API is unavailable')
endif
# The ICC.2 adapter uses the upstream C++ CMM, not a downgraded ICC.1 profile.
# The Majoris package supplies the pkg-config interface for the tested build.
iccdev = dependency('iccproflib', version: '>=2.3.1', required: true)
if not meson.get_compiler('cpp').links(
  '''
  #include <IccCmm.h>
  int main() {
    CIccCmm cmm(icSigRgbData, icSigXYZData, true);
    return cmm.GetSourceSamples() + cmm.HasXformsOfType(icXformTypeMpe);
  }
  ''',
  dependencies: iccdev,
  name: 'Required iccDEV colorimetric CMM API',
)
  error('The required ICC.2 CMM API is unavailable')
endif
# The 1.23.7 sequence decoder attaches the selected sample-entry HDR metadata
# and drains the decoder correctly when switching sample descriptions.
heif_minimum = '>=1.19'
if not get_option('sequence').disabled()
  heif_minimum = '>=1.23.7'
endif
heif = dependency('libheif', version: heif_minimum, required: true)
native_deps = [
  gio,
  json,
  math,
  dependency('vips', version: '>=8.14'),
  dependency('libraw'),
  dependency('lcms2'),
  iccdev,
  dependency('libbrotlidec'),
  heif,
  dependency('libpng'),
  dependency('libxml-2.0'),
  dependency('libcrypto'),
  dependency('libtiff-4', version: '>=4.5'),
  dependency('libopenjp2', version: '>=2.5'),
  dependency('zlib'),
  dependency('libzstd', version: '>=1.4'),
  dependency('OpenEXR', version: '>=3.1'),
  jxl,
  dependency('librsvg-2.0', version: '>=2.54'),
  dependency('MagickWand', version: '>=7.1'),
  astcenc,
  turbojpeg,
  ktx,
]
uhdr = dependency('libuhdr', version: '>=2.0.2', required: get_option('ultrahdr'))
ultra_containers = false
if uhdr.found()
  ultra_containers = c_compiler.compiles(
    '''
    #include <ultrahdr_api.h>
    int main(void) { return UHDR_CODEC_HEIF == UHDR_CODEC_AVIF; }
  ''',
    dependencies: uhdr,
    name: 'Majoris libuhdr HEIF and AVIF containers',
  )

  if get_option('ultrahdr').enabled() and not ultra_containers
    error('The required gain-map profile needs libuhdr HEIF and AVIF container APIs')
  endif
  native_deps += [uhdr]
endif
native_c_args = ['-DIMAGE_CODEC_JXL_SEQUENCE=1']
jxl_gain_map = c_compiler.links(
  '''
  #include <jxl/compressed_icc.h>
  #include <jxl/gain_map.h>
  int main(void) {
    JxlGainMapBundle bundle = {0};
    size_t size = 0;
    uint8_t bytes[64] = {0};
    uint8_t *icc = 0;
    return JxlICCProfileEncode(0, bytes, sizeof(bytes), &icc, &size) &&
        JxlICCProfileDecode(0, bytes, sizeof(bytes), &icc, &size) &&
        JxlGainMapGetBundleSize(&bundle, &size) &&
        JxlGainMapWriteBundle(&bundle, bytes, sizeof(bytes), &size) &&
        JxlGainMapReadBundle(&bundle, bytes, sizeof(bytes), &size);
  }
  ''',
  dependencies: jxl,
  name: 'JPEG XL gain-map bundle API',
)
if get_option('ultrahdr').enabled() and not jxl_gain_map
  error('The full gain-map profile requires libjxl gain-map bundle APIs')
endif
if jxl_gain_map
  native_c_args += ['-DIMAGE_CODEC_JXL_GAIN_MAP=1']
endif
avif_sequence = dependency('libavif', version: '>=1.1', required: get_option('sequence'))
heif_sequence = false
if not get_option('sequence').disabled()
  heif_sequence = c_compiler.links(
    '''
    #include <libheif/heif.h>
    #include <libheif/heif_sequences.h>
    int main(void) {
      heif_decoding_options *options = heif_decoding_options_alloc();
      options->ignore_sequence_editlist = 1;
      heif_track_options *track_options = heif_track_options_alloc();
      heif_track_options_set_timescale(track_options, 1000);
      heif_sequence_encoding_options *encoding = heif_sequence_encoding_options_alloc();
      encoding->gop_structure = heif_sequence_gop_structure_intra_only;
      encoding->save_alpha_channel = 1;
      heif_context_set_number_of_sequence_repetitions(0, 1);
      heif_track *track = 0;
      heif_context_add_visual_sequence_track(0, 1, 1, heif_track_type_image_sequence,
                                             track_options, encoding, &track);
      heif_track_encode_sequence_image(track, 0, 0, encoding);
      heif_track_encode_end_of_sequence(track, 0);
      return heif_track_get_number_of_repetitions(track);
    }
  ''',
    dependencies: heif,
    name: 'HEIF image-sequence decoding, encoding and loop control',
  )
  if get_option('sequence').enabled() and not heif_sequence
    error('The full sequence profile requires libheif 1.23.7 or newer image-sequence APIs')
  endif
endif
if avif_sequence.found()
  native_deps += avif_sequence
  native_c_args += '-DIMAGE_CODEC_AVIF_SEQUENCE=1'
endif
if get_option('avif_sequence_static_hdr') and not get_option('sequence').disabled()
  if not avif_sequence.found()
    error('AVIF sequence content-light metadata requires libavif')
  endif
  if meson.can_run_host_binaries()
    avif_hdr_probe = c_compiler.run(
      files('../tests/support/avif-static-hdr-probe.c')[0],
      dependencies: avif_sequence,
      name: 'AVIF sequence HDR content-light encode and decode',
    )
    if not avif_hdr_probe.compiled() or avif_hdr_probe.returncode() != 0
      error('AVIF sequence HDR metadata requires the qualified libavif fix in debian/dependencies/libavif')
    endif
  else
    message('Cross-build: AVIF content-light round trip must pass on the target before release')
  endif
  native_c_args += '-DIMAGE_CODEC_AVIF_SEQUENCE_STATIC_HDR=1'
endif
if heif_sequence
  native_c_args += '-DIMAGE_CODEC_HEIF_SEQUENCE=1'
  if c_compiler.has_member(
    'heif_decoding_options',
    'output_image_nclx_profile_passthrough',
    prefix: '#include <libheif/heif.h>',
    dependencies: heif,
  )
    native_c_args += '-DIMAGE_CODEC_HEIF_NCLX_PASSTHROUGH=1'
  endif
  if meson.can_run_host_binaries()
    heif_hdr_probe = c_compiler.run(
      files('../tests/support/heif-static-hdr-probe.c')[0],
      dependencies: [gio, heif, math, dependency('zlib')],
      args: native_c_args + [
        '-D_POSIX_C_SOURCE=200809L',
        '-I' + meson.current_source_dir(),
        meson.current_source_dir() / 'heif-sequence-writer.c',
        meson.current_source_dir() / 'heif-sequence-metadata.c',
        meson.current_source_dir() / 'heif-hdr-metadata.c',
        meson.current_source_dir() / 'hdr-metadata.c',
      ],
      name: 'HEIF independent sample HDR metadata encode and decode',
    )
    if not heif_hdr_probe.compiled() or heif_hdr_probe.returncode() != 0
      error('The HEIF sequence profile requires a functioning per-sample HDR metadata round trip')
    endif
  else
    message('Cross-build: HEIF independent HDR metadata round trip must pass on the target')
  endif
endif
if uhdr.found()
  native_c_args += ['-DIMAGE_CODEC_UHDR_AVAILABLE=1']
endif
if ultra_containers
  native_c_args += ['-DIMAGE_CODEC_UHDR_CONTAINERS=1']
endif
native_sources = files(
  'advanced-texture.c',
  'apng-reader.c',
  'apng-timing.c',
  'astc-codec.cpp',
  'bmp-rle.c',
  'bridge.c',
  'codec-catalog.c',
  'collection-writer.c',
  'color.c',
  'exr-collection.cpp',
  'exr-encoder.cpp',
  'exr-source.cpp',
  'farbfeld.c',
  'gain-map.c',
  'hdr-codecs.c',
  'hdr-icc-device.c',
  'hdr-icc-matrix.c',
  'hdr-icc-metadata.c',
  'hdr-icc-pair.c',
  'hdr-icc-mpe.c',
  'hdr-icc-multiplex.c',
  'hdr-icc-pcs.c',
  'hdr-icc-transform.c',
  'hdr-metadata.c',
  'hdr-transfer.c',
  'heif-collection.c',
  'heif-hdr-metadata.c',
  'heif-sequence-metadata.c',
  'icc-decode-budget.c',
  'iccmax-transform.cpp',
  'icon-collection.c',
  'icon-container.c',
  'icon-jpeg2000.c',
  'icon-legacy.c',
  'jpeg-precision.c',
  'jp2-codestream.c',
  'jp2-precision.c',
  'jxl.c',
  'jxl-gain-box.c',
  'jxl-gain-map.c',
  'jxl-sequence.c',
  'ktx-basis.c',
  'live-photo.c',
  'material-tiff.c',
  'metadata.c',
  'metadata-carrier.c',
  'metadata-heif.c',
  'motion-photo.c',
  'pixels.c',
  'png-gain-map-adapter.c',
  'png-gain-map.c',
  'portable-codecs.c',
  'portable-samples.c',
  'profiles.c',
  'raster-codecs.c',
  'raster-variants.c',
  'raw.c',
  'sequence-writer.c',
  'staged-input.c',
  'sequences.c',
  'svg.c',
  'texture-codecs.c',
  'tiff-compression.c',
  'tiff-layout.c',
  'tiff-metadata.c',
)
if heif_sequence
  native_sources += files('heif-sequence-writer.c', 'sequence-timeline.c')
endif
native_sources += uhdr.found() ? files('ultra.c') : files('ultra-unavailable.c')

native_bridge = static_library(
  'majoris-image-codecs',
  native_sources,
  include_directories: include_directories('..'),
  dependencies: native_deps,
  c_args: native_c_args,
)
native_api = declare_dependency(
  link_with: native_bridge,
  dependencies: native_deps,
  include_directories: include_directories('.'),
)

# The retired authoring algorithms remain available only to native decoder-fixture
# tests, never to the worker or thumbnailer. Recompile only the affected units.
if get_option('tests')
  fixture_sources = files(
    'advanced-texture.c',
    'gain-map.c',
    'hdr-icc-pair.c',
    'hdr-icc-transform.c',
    'jxl-gain-map.c',
    'png-gain-map-adapter.c',
    'png-gain-map.c',
    'texture-codecs.c',
  )
  fixture_sources += uhdr.found() ? files('ultra.c') : files('ultra-unavailable.c')
  native_fixture_bridge = static_library(
    'imagekit-test-fixture-codecs',
    fixture_sources,
    include_directories: include_directories('..'),
    dependencies: native_deps,
    c_args: native_c_args + ['-DIMAGE_CODEC_TEST_FIXTURES=1'],
  )
  native_fixture_api = declare_dependency(
    link_with: [native_fixture_bridge, native_bridge],
    dependencies: native_deps,
    include_directories: include_directories('.'),
  )
endif

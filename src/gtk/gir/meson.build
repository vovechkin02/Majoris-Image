# Vala 0.56 emits writable GIR properties for private setters even though
# their GObject param specs are read-only. Correct that metadata and omit
# outer namespace C prefix hints (ABI 1 uses responsibility-based names).
# Meson's library dependency tracks the generated GIR in Ninja.
custom_target('majoris-image-public-header',
  output: 'majoris-image.h',
  command: [python, files('../../../tools/prepare_header.py'), raw_header, '@OUTPUT@'],
  depends: image_lib,
  build_by_default: true,
  install: true,
  install_dir: get_option('includedir') / 'majoris-image',
)

gir = custom_target('majoris-image-public-gir',
  output: 'MajorisImage-0.1.gir',
  command: [python, files('../../../tools/prepare_gir.py'),
            raw_gir, '@OUTPUT@'],
  depends: image_lib,
  build_by_default: true,
  install: true,
  install_dir: get_option('datadir') / 'gir-1.0',
)
gir_compiler = find_program('g-ir-compiler', required: true)
custom_target('majoris-image-typelib',
  input: gir,
  output: 'MajorisImage-0.1.typelib',
  command: [gir_compiler, '--output', '@OUTPUT@', '@INPUT@'],
  build_by_default: true,
  install: true,
  install_dir: get_option('libdir') / 'girepository-1.0',
)

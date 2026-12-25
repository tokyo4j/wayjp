project('wayjp', 'c',
  version : '0.1',
  license : ['MIT', 'BSD-3-Clause', 'NAIST-2003'],
  default_options : ['c_std=c11', 'warning_level=2', 'buildtype=debugoptimized'])

cc = meson.get_compiler('c')

add_project_arguments('-D_DEFAULT_SOURCE', language : 'c')
add_project_arguments(cc.get_supported_arguments([
  '-Wundef',
  '-Wlogical-op',
  '-Wmissing-include-dirs',
  '-Wold-style-definition',
  '-Wpointer-arith',
  '-Winit-self',
  '-Wstrict-prototypes',
  '-Wimplicit-fallthrough=2',
  '-Wendif-labels',
  '-Wstrict-aliasing=2',
  # Makes -Wstrict-aliasing take effect at -O0 too.
  '-fstrict-aliasing',
  '-Woverflow',
  '-Wmissing-prototypes',
  '-Walloca',
  '-Wunused-macros',
  '-Wshadow',

  '-Wno-unused-parameter',
  '-Wno-expansion-to-defined',
]), language : 'c')

wayland_client = dependency('wayland-client')
wayland_protocols = dependency('wayland-protocols')
wayland_scanner = dependency('wayland-scanner', native : true)
xkbcommon = dependency('xkbcommon')
cairo = dependency('cairo')
pangocairo = dependency('pangocairo')
libsystemd = dependency('libsystemd')
math = cc.find_library('m')

# Wayland protocols
scanner = find_program(wayland_scanner.get_variable('wayland_scanner'), native : true)
protocol_dir = wayland_protocols.get_variable('pkgdatadir')
protocol_src = []
foreach xml : [
  'unstable/input-method/input-method-unstable-v1.xml',
  'unstable/text-input/text-input-unstable-v1.xml',
  'stable/viewporter/viewporter.xml',
  'staging/fractional-scale/fractional-scale-v1.xml',
]
  name = xml.split('/')[-1].replace('.xml', '')
  protocol_src += custom_target(name + '-client-header',
    input : protocol_dir / xml,
    output : name + '-client-protocol.h',
    command : [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
  protocol_src += custom_target(name + '-protocol-code',
    input : protocol_dir / xml,
    output : name + '-protocol.c',
    command : [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
endforeach

# Dictionary compiled from the data fetched by tools/fetch-*.sh
mkdict = executable('mkdict',
  'tools/mkdict.c',
  'src/bit_vector.c',
  'src/dict_builder.c',
  'src/kana.c',
  'src/trie.c',
  include_directories : include_directories('src'))
dict_inputs = [
  'data/mozc/id.def',
  'data/mozc/segmenter.def',
  'data/mozc/connection_single_column.txt',
  'data/mozc/symbol.tsv',
  'data/mozc/emoji_data.tsv',
  'data/mozc/emoticon.tsv',
  'data/mozc/single_kanji.tsv',
  'data/mozc/collocation.txt',
  'data/postcode.tsv',
]
foreach i : range(10)
  dict_inputs += 'data/mozc/dictionary0@0@.txt'.format(i)
endforeach
dict = custom_target('dict',
  input : dict_inputs,
  output : 'dict.bin',
  command : [mkdict, '@OUTPUT@', '@INPUT@'])
# Not listed as a source, since compilers do not report .incbin as a dependency
dict_data = custom_target('dict_data',
  input : 'src/dict_data.S',
  output : 'dict_data.o',
  depends : dict,
  command : [cc.cmd_array(), '-c', '-I@OUTDIR@', '@INPUT@', '-o', '@OUTPUT@'])

engine_src = [dict_data, files(
  'src/bit_vector.c',
  'src/composer.c',
  'src/config.c',
  'src/converter.c',
  'src/date.c',
  'src/dict.c',
  'src/dict_builder.c',
  'src/engine.c',
  'src/era.c',
  'src/history.c',
  'src/kana.c',
  'src/keymap.c',
  'src/lattice.c',
  'src/number.c',
  'src/reverse.c',
  'src/romaji_table.c',
  'src/suggestion.c',
  'src/texts.c',
  'src/trie.c',
)]

executable('wayjp',
  'src/main.c',
  'src/popup.c',
  'src/tray.c',
  engine_src,
  protocol_src,
  dependencies : [wayland_client, xkbcommon, cairo, pangocairo, libsystemd, math],
  install : true)

# Lets KWin offer wayjp as a virtual keyboard (input method)
install_data('data/wayjp.desktop', install_dir : get_option('datadir') / 'applications')

install_data('data/config.example', install_dir : get_option('datadir') / 'doc/wayjp')

license_dir = get_option('datadir') / 'licenses/wayjp'
install_data('LICENSE', install_dir : license_dir)
install_data('data/mozc/LICENSE', install_dir : license_dir, rename : 'LICENSE.mozc')

executable('convert',
  'tools/convert.c',
  engine_src,
  include_directories : include_directories('src'),
  dependencies : [xkbcommon, math])

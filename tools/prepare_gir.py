"""Normalize Vala 0.56 GIR metadata to the public contract."""

import sys
import xml.etree.ElementTree as ET
from pathlib import Path

CORE = 'http://www.gtk.org/introspection/core/1.0'
NAMESPACES = {'': CORE, 'c': 'http://www.gtk.org/introspection/c/1.0',
              'glib': 'http://www.gtk.org/introspection/glib/1.0'}
# All current public properties are read-only. Keep the explicit contract small
# and fail if a new property is introduced instead of silently changing it.
READ_ONLY = {
    'ImageView': {'load-state', 'info', 'fit-mode', 'zoom', 'rotation', 'playing', 'flipped-horizontal', 'flipped-vertical'},
    'ImageInfo': {'format', 'width', 'height', 'bit-depth', 'has-alpha', 'is-hdr',
                  'image-count', 'image-index', 'frame-duration-ms', 'play-count',
                  'is-animated'},
}


def prepare(source: Path, destination: Path) -> None:
    """Preserve generated signatures; correct property flags and namespace prefixes."""
    for prefix, uri in NAMESPACES.items():
        ET.register_namespace(prefix, uri)
    tree = ET.parse(source)
    namespace = tree.getroot().find(f'{{{CORE}}}namespace')
    if namespace is None or namespace.get('name') != 'MajorisImage':
        raise ValueError('Unexpected compiler-generated GIR namespace')
    # The Vala namespace remains branded, but its C types have no common
    # identifier or symbol prefix. The writer derives these from the outer
    # namespace, so remove those optional, inapplicable metadata hints.
    for attribute in ("prefix", "identifier-prefixes", "symbol-prefixes"):
        namespace.attrib.pop(f"{{{NAMESPACES['c']}}}{attribute}", None)
    for name, expected in READ_ONLY.items():
        cls = namespace.find(f'{{{CORE}}}class[@name="{name}"]')
        if cls is None:
            raise ValueError(f'Missing generated GIR class {name}')
        properties = {node.get('name'): node for node in cls.findall(f'{{{CORE}}}property')}
        if properties.keys() != expected:
            raise ValueError(f'Unexpected generated GIR property inventory for {name}')
        for prop in properties.values():
            if prop.get('construct') == '1' or prop.get('construct-only') == '1':
                raise ValueError('Unexpected construct property')
            prop.attrib.pop('writable', None)
    tree.write(destination, encoding='utf-8', xml_declaration=True)


if __name__ == '__main__':
    prepare(Path(sys.argv[1]), Path(sys.argv[2]))

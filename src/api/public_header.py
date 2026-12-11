"""Keep Vala's hidden GType declarations out of installed C headers."""

import re
import sys
from pathlib import Path


def public_declarations(header: str) -> str:
    """Remove only compiler-generated scaffolding for hidden GTypes."""
    hidden = re.findall(
        r"^\s*G_GNUC_INTERNAL GType (image_kit_\w+)_get_type \([^\n]*\n"
        r"G_DEFINE_AUTOPTR_CLEANUP_FUNC \((ImageKit\w+), g_object_unref\)$",
        header,
        re.MULTILINE,
    )
    for symbol, ctype in hidden:
        stem = symbol.upper().removeprefix("IMAGE_KIT_")
        header = re.sub(
            rf"^#define IMAGE_KIT_(?:(?:TYPE|IS)_)?{stem}(?:\(|_| )[^\n]*\n"
            rf"|^typedef struct _{ctype}(?:Class)? {ctype}(?:Class)?;\n"
            rf"|^ *G_GNUC_INTERNAL GType {symbol}_get_type [^\n]*\n"
            rf"|^G_DEFINE_AUTOPTR_CLEANUP_FUNC \({ctype}, g_object_unref\)\n",
            "",
            header,
            flags=re.MULTILINE,
        )
        if re.search(rf"\b(?:_?{ctype}(?:Class|Private)?|{symbol}_\w+)\b", header):
            raise ValueError(f"Public declaration depends on private type {ctype}")
    if "G_GNUC_INTERNAL" in header:
        raise ValueError("Unexpected hidden declaration in generated header")
    return header


def main() -> None:
    """Write the public header for the development package."""
    source, target = map(Path, sys.argv[1:])
    target.write_text(public_declarations(source.read_text(encoding="utf-8")), encoding="utf-8")


if __name__ == "__main__":
    main()

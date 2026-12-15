"""Remove Vala's internal type forward declarations from the installed C header."""

import re
import sys
from pathlib import Path


def main() -> None:
    """Copy the generated header, excluding the two private decoder types."""
    source, output = map(Path, sys.argv[1:])
    private_type = re.compile(
        r"MajorisImage(?:DecodedImage|ImageLoader)(?:Class)?\b|"
        r"majoris_image_(?:decoded_image|image_loader)_|"
        r"MAJORIS_IMAGE_(?:\w+_)?(?:DECODED_IMAGE|IMAGE_LOADER)\b"
    )
    lines = source.read_text(encoding="utf-8").splitlines(keepends=True)
    output.write_text(
        "".join(line for line in lines if not private_type.search(line)),
        encoding="utf-8",
    )


if __name__ == "__main__":
    main()

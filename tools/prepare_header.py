"""Remove Vala's internal type forward declarations from the installed C header."""

import re
import sys
from pathlib import Path


def main() -> None:
    """Copy the generated header, excluding the two private decoder types."""
    source, output = map(Path, sys.argv[1:])
    private_type = re.compile(
        r"(?:DecodedImage|ImageLoader)(?:Class|Private)?\b|"
        r"(?:decoded_image|image_loader)_|"
        r"(?:[A-Z_]+_)?(?:DECODED_IMAGE|IMAGE_LOADER)(?:_[A-Z_]+)?\b"
    )
    lines = source.read_text(encoding="utf-8").splitlines(keepends=True)
    output.write_text(
        "".join(line for line in lines if not private_type.search(line)),
        encoding="utf-8",
    )


if __name__ == "__main__":
    main()

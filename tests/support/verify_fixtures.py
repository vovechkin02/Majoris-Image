"""Verify the frozen fixture inventory and report unresolved coverage explicitly."""

import argparse
from pathlib import Path

from fixture_catalog import CATALOG, verify_catalog


def main() -> int:
    """Check fixture checksums and optionally require complete coverage."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--catalog", type=Path, default=CATALOG)
    parser.add_argument("--require-all", action="store_true")
    args = parser.parse_args()
    try:
        catalog = verify_catalog(args.catalog, require_all=args.require_all)

    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, f"Fixture verification failed: {error}\n")
    print(f"Verified {len(catalog['cases'])} fixture files and all pixel references")
    represented = len(catalog["formats"]) - len(catalog["missing_baselines"])
    print(f"Represented format families: {represented}/{len(catalog['formats'])}")
    print(f"Missing baselines: {catalog['missing_baselines']}")
    print(f"Pending requirements: {catalog['pending_requirements']}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())

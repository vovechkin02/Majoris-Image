"""Audit declaration documentation in the project's handwritten source subset."""

import argparse
import ast
import re
from collections import Counter
from pathlib import Path

# Tokenize before examining scopes so literal braces and comments are inert.
TOKENS = re.compile(
    r'/\*\*.*?\*/|/\*.*?\*/|//[^\n]*|""".*?"""|@?"(?:\\.|[^"\\])*"'
    r"|'(?:\\.|[^'\\])*'|[A-Za-z_][A-Za-z_0-9]*|[^\s]",
    re.DOTALL,
)
SOURCE_DIRECTORIES = ("src", "tests", "tools", "examples", "native", "include")
VISIBILITIES = ("public", "protected", "internal", "private")
FILLER = {"a", "an", "the", "this", "is", "of", "for", "todo", "tbd", "fixme",
          "documentation", "summary", "placeholder", "method", "function", "class",
          "property", "constructor", "type", "does", "gets", "sets", "get", "set",
          "something", "stuff", "here", "description"}


def words(text: str) -> set[str]:
    """Normalize identifier and prose words, including camel-case boundaries."""
    text = re.sub(r"([a-z0-9])([A-Z])", r"\1 \2", text)
    return set(re.findall(r"[a-z0-9]+", text.lower()))


def meaningful(comment: str, name: str) -> bool:
    """Reject empty, placeholder and identifier-only descriptions conservatively."""
    return bool(words(comment) - words(name) - FILLER)


def python_declarations(source: str) -> list[tuple[int, str, bool, str]]:
    """Return module and callable/type documentation and conventional visibility."""
    tree = ast.parse(source)
    module_documented = meaningful(ast.get_docstring(tree) or "", "module")
    results = [(1, "module", module_documented, "module")]
    for node in ast.walk(tree):
        if isinstance(node, (ast.ClassDef, ast.FunctionDef, ast.AsyncFunctionDef)):
            visibility = "private" if node.name.startswith("_") else "public"
            found = meaningful(ast.get_docstring(node) or "", node.name)
            results.append((node.lineno, node.name, found, visibility))
    return results


def vala_declarations(
    source: str, *, native: bool = False
) -> list[tuple[int, str, bool, str]]:
    """Inspect declaration scopes, including enum values and grouped fields.

    This bounded lexical scanner complements compiler and human review. It does
    not claim to parse every possible Vala expression or prove prose accuracy.
    """
    tokens = list(TOKENS.finditer(source))
    results = []

    def skip_group(index: int, opening: str, closing: str) -> int:
        """Return the token after a balanced group or reject malformed source."""
        depth = 0
        for position in range(index, len(tokens)):
            value = tokens[position].group()
            if value == opening:
                depth += 1
            elif value == closing:
                depth -= 1
                if depth == 0:
                    return position + 1
        raise ValueError(f"Unbalanced {opening}{closing} group")

    def record(index: int, name: str, comment: str, visibility: str) -> None:
        """Record the declaration's source line, summary status and visibility."""
        line = source.count("\n", 0, tokens[index].start()) + 1
        results.append((line, name, meaningful(comment, name), visibility))

    def enum_members(index: int, visibility: str) -> int:
        """Require a separate description for each enum/error-domain member."""
        comment = ""
        while index < len(tokens):
            value = tokens[index].group()
            if value == "}":
                return index + 1
            if value == ";":
                return scan(index + 1, nested=True)
            if value.startswith("/**"):
                comment = value[3:-2]
                index += 1
                continue
            if value.startswith(("/*", "//")) or value == ",":
                index += 1
                continue
            if value == "[":
                index = skip_group(index, "[", "]")
                continue
            record(index, value, comment, visibility)
            comment = ""
            index += 1
            while index < len(tokens) and tokens[index].group() not in (",", "}", ";"):
                value = tokens[index].group()
                if value in ("(", "[", "{"):
                    closing = {"(": ")", "[": "]", "{": "}"}[value]
                    index = skip_group(index, value, closing)
                else:
                    index += 1
        raise ValueError("Unclosed enum declaration")

    def scan(index: int, nested: bool = False) -> int:
        """Collect nested declarations without entering executable method bodies."""
        comment = ""
        while index < len(tokens):
            value = tokens[index].group()
            if value == "}":
                if not nested:
                    raise ValueError("Unexpected closing brace")
                return index + 1
            if value.startswith("/**"):
                comment = value[3:-2]
                index += 1
                continue
            if value.startswith(("/*", "//")):
                index += 1
                continue
            if value == "[":
                index = skip_group(index, "[", "]")
                continue
            start = index
            header = []
            field_starts = []
            generic_depth = 0
            while index < len(tokens):
                value = tokens[index].group()
                if value in ("{", ";", "}"):
                    break
                if value in ("(", "["):
                    header.append(value)
                    index = skip_group(index, value, ")" if value == "(" else "]")
                    continue
                if value == "<" and "=" not in header:
                    generic_depth += 1
                elif value == ">" and generic_depth:
                    generic_depth -= 1
                elif value == "," and not generic_depth:
                    field_starts.append(index + 1)
                header.append(value)
                index += 1
            if index == len(tokens) or value == "}" or not header:
                raise ValueError("Incomplete declaration")
            is_namespace = header[0] == "namespace"
            is_using = header[0] == "using"
            type_kinds = ("class", "interface", "struct", "enum", "errordomain")
            kind = next((kind for kind in type_kinds if kind in header), None)
            if native and (value == ";" or "=" in header or "(" in header):
                kind = None
            visibility = next(
                (word for word in header if word in VISIBILITIES), "private"
            )
            if native:
                visibility = "private" if "static" in header or kind or nested else "public"
            if not is_namespace and not is_using:
                if kind:
                    name = header[header.index(kind) + 1]
                elif "(" in header and ("=" not in header or header.index("(") <
                                        header.index("=")):
                    name = header[header.index("(") - 1]
                else:
                    end = min((header.index(t) for t in ("=", ",") if t in header),
                              default=len(header))
                    name = next((t for t in reversed(header[:end]) if t.isidentifier()),
                                "unknown")
                record(start, name, comment, visibility)
                if value == ";" and not kind and "(" not in header:
                    for member in field_starts:
                        record(member, tokens[member].group(), "", visibility)
            comment = ""
            if value == ";":
                index += 1
            elif kind in ("enum", "errordomain"):
                index = enum_members(index + 1, visibility)
            elif is_namespace or kind:
                index = scan(index + 1, nested=True)
            else:
                index = skip_group(index, "{", "}")
                if index < len(tokens) and tokens[index].group() == ";":
                    index += 1
            if native and kind and value == "{":
                if header[0] == "typedef" and index < len(tokens):
                    if tokens[index].group() == name:
                        index += 1
                if index >= len(tokens) or tokens[index].group() != ";":
                    raise ValueError("Expected semicolon after native type")
                index += 1
        if nested:
            raise ValueError("Unclosed declaration scope")
        return index

    scan(0)
    return results


def c_declarations(source: str) -> list[tuple[int, str, bool, str]]:
    """Inspect simple C functions using the same balanced declaration scanner.

    Current C includes the private worker and installed consumers.
    Preprocessor directives are removed without shifting source line numbers.
    Complex C/C++ declaration forms require extending this checker deliberately.
    """
    cleaned = re.sub(r"(?m)^\s*#[^\n]*", lambda m: "\n" * m[0].count("\n"), source)
    # Access labels are not declarations; preserve line numbers for simple C++ adapters.
    cleaned = re.sub(r"(?m)^\s*(?:public|private|protected):", lambda m: "\n" * m[0].count("\n"), cleaned)
    # A delegating/base member initializer list belongs to the constructor body.
    return vala_declarations(cleaned, native=True)


def check_sources(root: Path) -> int:
    """Report coverage per file and visibility and fail missing summaries."""
    total = 0
    missing = 0
    coverage = Counter()
    uncovered_counts = Counter()
    scanners = {
        ".py": python_declarations, ".vala": vala_declarations, ".c": c_declarations,
        ".h": c_declarations, ".cpp": c_declarations
    }
    for directory in SOURCE_DIRECTORIES:
        for path in sorted((root / directory).rglob("*")):
            if not path.is_file() or "__pycache__" in path.parts:
                continue
            if path.suffix in (".hpp", ".cc", ".hh"):
                raise ValueError(f"Add native documentation coverage for {path}")
            if path.suffix not in scanners:
                continue
            declarations = scanners[path.suffix](path.read_text(encoding="utf-8"))
            uncovered = []
            for line, name, found, visibility in declarations:
                coverage[visibility] += 1
                if not found:
                    uncovered.append((line, name, visibility))
                    uncovered_counts[visibility] += 1
            total += len(declarations)
            missing += len(uncovered)
            print(f"{path.relative_to(root)}: {len(declarations) - len(uncovered)}"
                  f"/{len(declarations)} documented")
            for line, name, visibility in uncovered:
                print(f"  {line}: Inadequate documentation: {visibility} {name}")
    if total == 0:
        print("No handwritten declarations found.")
        return 1
    for visibility, count in sorted(coverage.items()):
        documented = count - uncovered_counts[visibility]
        print(f"{visibility}: {documented}/{count} documented")
    print(f"Total: {total - missing}/{total} documented; {missing} missing")
    return int(missing != 0)


def main() -> int:
    """Validate the supplied source tree and report a nonzero status on failure."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    args = parser.parse_args()
    try:
        return check_sources(args.root)
    except (OSError, SyntaxError, ValueError) as error:
        print(f"Documentation check failed: {error}")
        return 1


if __name__ == "__main__":
    raise SystemExit(main())

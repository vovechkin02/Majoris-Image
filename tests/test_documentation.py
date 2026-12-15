"""Regression checks for the foundation's declaration documentation gate."""

import sys
import unittest
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from check_documentation import (  # noqa: E402
    c_declarations,
    python_declarations,
    vala_declarations,
)


class DocumentationTests(unittest.TestCase):
    """Exercise documented and undocumented declarations and nested scopes."""

    def test_python_missing_docstrings(self) -> None:
        """Detect a missing method docstring without rejecting its documented class."""
        source = '''"""Module contract."""
class Example:
    """Class contract."""
    def method(self):
        return 1
'''
        self.assertEqual(
            [entry[1] for entry in python_declarations(source) if not entry[2]],
            ["method"],
        )

    def test_vala_scope_and_missing_member(self) -> None:
        """Ignore method-body tokens and report an undocumented property."""
        source = '''namespace Sample {
    /** Holds example data. */
    public class Record : GLib.Object {
        /** Creates a record. */
        public Record () {
            var text = "{ }";
        }
        public int count { get; set; }
    }
}'''
        results = vala_declarations(source)
        self.assertEqual(len(results), 3)
        self.assertEqual([entry[2] for entry in results], [True, True, False])

    def test_vala_annotations(self) -> None:
        """Keep a documentation block attached across a declaration attribute."""
        source = '''/** Registers the operation. */
[CCode (cname = "sample")]
public void operation () {
    return;
}'''
        self.assertEqual(len(vala_declarations(source)), 1)
        self.assertTrue(vala_declarations(source)[0][2])

    def test_meaningless_documentation(self) -> None:
        """Reject placeholder and identifier-only summaries in both languages."""
        source = '/** foo */ public void foo () {}'
        self.assertFalse(vala_declarations(source)[0][2])
        source = ('"""Module contract."""\ndef calculate_total():\n'
                  '    """Calculate total."""')
        self.assertFalse(python_declarations(source)[1][2])
        self.assertFalse(vala_declarations('/** TODO */ int count;')[0][2])

    def test_enum_members_and_fields(self) -> None:
        """Report each enum member and reject undocumented grouped fields."""
        source = """/** Describes readiness for use. */
public enum Status {
    /** Work has finished. */ READY,
    PENDING
}
/** Holds counters for work. */
private class Counts {
    /** Number of completed requests. */
    public int completed, failed;
}"""
        entries = vala_declarations(source)
        self.assertEqual([item[1] for item in entries if not item[2]],
                         ["PENDING", "failed"])
        self.assertEqual(entries[1][3], "public")

    def test_c_consumer(self) -> None:
        """Find a C entry point despite preprocessor includes and nested braces."""
        source = ("#include <stdio.h>\n/** Runs a consumer. */\n"
                  "int main(void) { return 0; }")
        self.assertEqual(c_declarations(source), [(3, "main", True, "public")])

    def test_native_types(self) -> None:
        """Check named native typedef fields and enum members without false positives."""
        source = """/** Stores decoded pixels. */
typedef struct Image {
    /** Horizontal sample count. */
    int width;
    int height;
} Image;
/** Identifies a reader family. */
enum Format {
    /** Portable network graphics. */ PNG,
    JPEG
};
/** Reads an input. */
static int read_image(void) { return 0; }
"""
        results = c_declarations(source)
        self.assertEqual([entry[1] for entry in results if not entry[2]], ["height", "JPEG"])
        self.assertEqual(len(results), 7)

    def test_native_struct_initializer(self) -> None:
        """Distinguish a listener initializer and a struct-returning function from types."""
        source = """/** Holds a callback. */
struct Listener {
    /** Receives notifications. */
    int callback;
};
/** Supplies the registered listener. */
static const struct Listener listener = { .callback = 0 };
/** Returns the registered callback record. */
static struct Listener get_listener(void) { return listener; }
"""
        results = c_declarations(source)
        self.assertEqual([entry[1] for entry in results],
                         ["Listener", "callback", "listener", "get_listener"])
        self.assertTrue(all(entry[2] for entry in results))


if __name__ == "__main__":
    unittest.main()

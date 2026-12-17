import unittest

from tests.source_text import function_body, method_body, strip_comments, strip_non_code


class SourceTextTests(unittest.TestCase):
    def test_brace_matching_ignores_literal_and_comment_braces(self):
        source = '''void show() {
    const char* literal = "} {";
    // } comment
    const char* brace = "{";
}
void next() { }'''
        body = function_body(source, "void show()", keep_strings=True)
        self.assertIn('const char* literal = "} {";', body)
        self.assertIn('const char* brace = "{";', body)
        self.assertNotIn("comment", body)
        self.assertNotIn("next", body)
        self.assertTrue(body.rstrip().endswith('const char* brace = "{";'))
        self.assertEqual(
            method_body(source, r"void\s+show\s*\(\s*\)\s*\{", keep_strings=True),
            body)

    def test_literal_stripped_body_masks_braces_and_strings(self):
        source = 'void show() {\n    const char* literal = "} {";\n}'
        body = function_body(source, "void show()")
        self.assertIn("const char* literal =", body)
        self.assertNotIn("}", body)
        self.assertNotIn('"', body)

    def test_strip_helpers_keep_offsets(self):
        source = 'char* text = "// not a comment"; // real comment'
        self.assertEqual(len(strip_comments(source)), len(source))
        self.assertEqual(len(strip_non_code(source)), len(source))
        self.assertIn('"// not a comment"', strip_comments(source))
        self.assertNotIn("// not a comment", strip_non_code(source))
        self.assertNotIn("real comment", strip_comments(source))


if __name__ == "__main__":
    unittest.main()

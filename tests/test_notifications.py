import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / ".github/scripts"))

from notify_telegram import format_message


class NotificationTests(unittest.TestCase):
    def test_started_message_escapes_ref_and_links_run(self):
        message = format_message("started", "unknown", "feature/<test>", "abcdef1234", "https://github.com/example/repo/actions/runs/12")
        self.assertIn("YinZero CI started", message)
        self.assertIn("feature/&lt;test&gt;", message)
        self.assertIn("abcdef1", message)
        self.assertIn('href="https://github.com/example/repo/actions/runs/12"', message)

    def test_failure_message_has_clear_action(self):
        message = format_message("finished", "failure", "main", "1234567", "https://example.test/run")
        self.assertIn("YinZero CI failed", message)
        self.assertIn("failing step and its log", message)

    def test_workflow_name_is_included(self):
        message = format_message("finished", "success", "main", "1234567",
                                "https://example.test/run", "YinZero Release")
        self.assertIn("YinZero Release passed", message)


if __name__ == "__main__":
    unittest.main()

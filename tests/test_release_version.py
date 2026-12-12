import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / ".github/scripts"))

from release_version import bump_version, release_kind, update_metadata


class ReleaseVersionTests(unittest.TestCase):
    def test_commit_history_selects_semver_bump(self):
        self.assertEqual(release_kind(["fix(ci): repair build", "docs: clarify setup"]), "patch")
        self.assertEqual(release_kind(["feat: detect new interfaces", "fix: guard paths"]), "minor")
        self.assertEqual(release_kind(["fix!: remove unsafe legacy behavior"]), "major")
        self.assertEqual(release_kind(["docs: update\n\nBREAKING CHANGE: config key removed"]), "major")

    def test_bump_resets_lower_components(self):
        self.assertEqual(bump_version("v8.0.2", "patch"), "v8.0.3")
        self.assertEqual(bump_version("v8.0.2", "minor"), "v8.1.0")
        self.assertEqual(bump_version("v8.0.2", "major"), "v9.0.0")
        with self.assertRaises(ValueError):
            bump_version("8.0", "patch")

    def test_metadata_updates_zip_and_native_versions_together(self):
        with tempfile.TemporaryDirectory(prefix="yinzero-release-") as temp:
            module = Path(temp) / "module.prop"
            header = Path(temp) / "yinzero.h"
            module.write_text("version=v8.0.2\nversionCode=82\n", encoding="utf-8")
            header.write_text('#define YZ_VERSION_STR   "v8.0.2"\n#define YZ_VERSION_CODE  82\n',
                              encoding="utf-8")
            self.assertEqual(update_metadata(module, header, "v8.1.0"), 83)
            self.assertIn("version=v8.1.0\nversionCode=83\n", module.read_text())
            self.assertIn('YZ_VERSION_STR   "v8.1.0"', header.read_text())
            self.assertIn("YZ_VERSION_CODE  83", header.read_text())


if __name__ == "__main__":
    unittest.main()

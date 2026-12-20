import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "scripts"))

from release_version import android_code, compute  # noqa: E402

FLOOR = (0, 30, 0)
TAGS = ["v0.31.0", "v0.32.0", "v0.33.0", "v0.9.0"]


class ReleaseVersionTests(unittest.TestCase):
    def test_first_beta_targets_next_minor(self):
        result = compute("beta", "minor", FLOOR, TAGS, [])

        self.assertEqual(result["tag"], "v0.34.0-beta.1")
        self.assertEqual(result["prerelease"], "true")
        self.assertEqual(result["previous"], "v0.33.0")

    def test_alpha_and_beta_share_one_counter(self):
        tags = TAGS + ["v0.34.0-beta.1", "v0.34.0-alpha.2"]
        result = compute("beta", "minor", FLOOR, tags, [])

        self.assertEqual(result["tag"], "v0.34.0-beta.3")
        self.assertEqual(result["previous"], "v0.34.0-alpha.2")

    def test_counter_survives_pruned_older_tags(self):
        # CI deletes all but the newest prereleases (and their tags).
        tags = TAGS + ["v0.34.0-beta.6", "v0.34.0-beta.7", "v0.34.0-alpha.5"]
        result = compute("beta", "minor", FLOOR, tags, [])

        self.assertEqual(result["tag"], "v0.34.0-beta.8")

    def test_rerun_on_tagged_commit_reuses_tag(self):
        tags = TAGS + ["v0.34.0-beta.1", "v0.34.0-beta.2"]
        result = compute("beta", "minor", FLOOR, tags, ["v0.34.0-beta.1"])

        self.assertEqual(result["tag"], "v0.34.0-beta.1")

    def test_stable_bumps_latest_stable(self):
        tags = TAGS + ["v0.34.0-beta.5"]

        self.assertEqual(compute("stable", "minor", FLOOR, tags, [])["tag"], "v0.34.0")
        self.assertEqual(compute("stable", "patch", FLOOR, tags, [])["tag"], "v0.33.1")
        self.assertEqual(compute("stable", "major", FLOOR, tags, [])["tag"], "v1.0.0")
        self.assertEqual(compute("stable", "minor", FLOOR, tags, [])["previous"], "v0.33.0")
        self.assertEqual(compute("stable", "minor", FLOOR, tags, [])["prerelease"], "false")

    def test_version_file_acts_as_floor(self):
        self.assertEqual(compute("stable", "minor", (1, 0, 0), TAGS, [])["tag"], "v1.0.0")
        self.assertEqual(compute("beta", "minor", (1, 0, 0), TAGS, [])["tag"], "v1.0.0-beta.1")
        self.assertEqual(compute("beta", "minor", (0, 1, 0), [], [])["tag"], "v0.1.0-beta.1")

    def test_android_codes_increase_through_a_cycle(self):
        stable = int(compute("stable", "minor", FLOOR, TAGS, [])["android_code"])
        beta = int(compute("beta", "minor", FLOOR, TAGS, [])["android_code"])
        later = int(compute("beta", "minor", FLOOR, TAGS + ["v0.34.0-beta.1"], [])["android_code"])
        legacy = 33_000

        self.assertGreater(beta, legacy)
        self.assertGreater(later, beta)
        self.assertGreater(stable, later)

    def test_android_code_limits(self):
        self.assertLess(android_code((20, 999, 99), 999), 2**31)

        with self.assertRaises(ValueError):
            android_code((21, 0, 0), 1)


if __name__ == "__main__":
    unittest.main()

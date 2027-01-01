"""Check the support cutoff and release artifact completeness."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location('build_targets', Path(__file__).resolve().parents[1]/'scripts/build_targets.py')
targets = importlib.util.module_from_spec(spec)
spec.loader.exec_module(targets)


class BuildTargetsTest(unittest.TestCase):
    def test_stable_cutoff_and_exact_release_assets(self):
        for family, names in (
            ('official', [f'1.{minor}.0' for minor in range(8)]),
            ('unleashed', [f'unlshd-{number:03}' for number in range(90, 98)]),
        ):
            releases = [{'tag_name': name} for name in names]
            releases += [{'tag_name': names[-1]+'-rc1'}, {'tag_name': '9.0.0', 'draft': True},
                         {'tag_name': 'unlshd-999', 'prerelease': True}]
            self.assertEqual(targets.stable_releases(family, releases), list(reversed(names[2:])))
            with self.assertRaises(ValueError):
                targets.stable_releases(family, releases[:5])
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            path = folder/'supported-firmware.json'
            path.write_text(json.dumps({'targets': [{'file': 'test.fap'}]}))
            with self.assertRaises(ValueError):
                targets.finalize(path, folder)
            (folder/'test.fap').write_bytes(b'app')
            targets.finalize(path, folder)
            (folder/'old.fap').write_bytes(b'old')
            with self.assertRaises(ValueError):
                targets.finalize(path, folder)

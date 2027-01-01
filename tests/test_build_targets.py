"""Check the support cutoff and release artifact completeness."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import sys

spec = importlib.util.spec_from_file_location('build_targets', Path(__file__).resolve().parents[1]/'scripts/build_targets.py')
targets = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = targets
spec.loader.exec_module(targets)
prepare_spec = importlib.util.spec_from_file_location('prepare_sdk', Path(__file__).resolve().parents[1]/'scripts/prepare_sdk.py')
prepare = importlib.util.module_from_spec(prepare_spec)
prepare_spec.loader.exec_module(prepare)


class BuildTargetsTest(unittest.TestCase):
    def test_unreviewed_latest_sdk_blocks_the_build(self):
        releases = [{'tag_name': f'1.{minor}.0'} for minor in range(6)]
        with patch.object(targets, 'read_url', return_value=json.dumps(releases).encode()):
            with self.assertRaisesRegex(ValueError, 'no reviewed checksum'):
                targets.resolve('v0.1.0', {'targets': {}, 'toolchains': {}})

    def test_replaced_sdk_is_rejected_before_extraction(self):
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            pins = {'targets': {'test': {'url': 'https://example.invalid/sdk.zip', 'sha256': '0'*64,
                                       'toolchain': 'test'}}, 'toolchains': {'test': {}}}
            with patch.object(prepare.platform, 'system', return_value='Linux'), \
                 patch.object(prepare.platform, 'machine', return_value='x86_64'), \
                 patch.object(prepare.PINS_PATH.__class__, 'read_text', return_value=json.dumps(pins)), \
                 patch.object(prepare, 'read_url', return_value=b'replaced archive'):
                with self.assertRaisesRegex(ValueError, 'checksum mismatch'):
                    prepare.prepare('test', folder/'input')
                self.assertFalse((folder/'input/tools').exists())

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

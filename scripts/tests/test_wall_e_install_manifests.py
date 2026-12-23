import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class InstallManifestTests(unittest.TestCase):
    def generator(self):
        path = ROOT/'scripts/wall_e_install_manifests.py'
        self.assertTrue(path.is_file(), 'Separated install/upgrade manifest generator missing')
        spec = importlib.util.spec_from_file_location('install_manifests', path)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        return module

    def fixture(self, root):
        files = {'bootloader/bootloader.bin': (0, 64),
                 'partition_table/partition-table.bin': (0x8000, 3072),
                 'ota_data_initial.bin': (0xE000, 8192),
                 'nvs.bin': (0x11000, 61440),
                 'xiaozhi.bin': (0x20000, 4096),
                 'generated_assets.bin': (0x800000, 4096)}
        for name, (_, size) in files.items():
            p = root/name
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(b'\xff'*size)
        data = dict(flash_settings=dict(flash_mode='dio',flash_freq='80m',flash_size='16MB'),
                    flash_files={hex(address): name for name, (address, _) in files.items()
                                 if name != 'nvs.bin'})
        (root/'flasher_args.json').write_text(json.dumps(data))

    def test_first_install_and_upgrade_have_distinct_protected_sets(self):
        module = self.generator()
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            self.fixture(root)
            first, upgrade = module.build_manifests(root)
            self.assertEqual(len(first['files']), 6)
            self.assertEqual({p['file'] for p in upgrade['files']},
                             {'xiaozhi.bin','generated_assets.bin'})
            for p in upgrade['files']:
                self.assertFalse(p['sector_start'] < 0x20000 and p['sector_end'] > 0x9000)
            self.assertTrue(upgrade['preserve_runtime_nvs'])
            self.assertTrue(first['first_install_only'])

    def test_default_seed_registration_is_rejected(self):
        module = self.generator()
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp)
            self.fixture(root)
            p=root/'flasher_args.json'
            data=json.loads(p.read_text())
            data['flash_files']['0x11000']='nvs.bin'
            p.write_text(json.dumps(data))
            with self.assertRaisesRegex(ValueError, 'runtime NVS'):
                module.build_manifests(root)

    def test_bad_flash_mode_or_oversize_app_stops(self):
        module = self.generator()
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp)
            self.fixture(root)
            (root/'xiaozhi.bin').write_bytes(b'\x00'*(0x3f0000+1))
            with self.assertRaises(ValueError):
                module.build_manifests(root)


if __name__=='__main__': unittest.main()

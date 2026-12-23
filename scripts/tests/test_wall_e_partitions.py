import csv
import importlib.util
import io
import json
import os
import unittest
from unittest.mock import patch
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CSV = ROOT / 'partitions/v2/wall-e-s3-nvs-preserve-16m.csv'
SDK = Path(os.environ.get('IDF_PATH', '.'))
spec = importlib.util.spec_from_file_location('partition_contract', SDK / 'components/partition_table/gen_esp32part.py')
part = importlib.util.module_from_spec(spec)
spec.loader.exec_module(part)


class WallEPartitionContractTests(unittest.TestCase):
    def test_configure_guard_rejects_stale_phase1_table(self):
        guard_spec = importlib.util.spec_from_file_location('wall_e_guard', ROOT / 'scripts/validate_wall_e_partitions.py')
        guard = importlib.util.module_from_spec(guard_spec)
        guard_spec.loader.exec_module(guard)
        guard.validate_layout(CSV, SDK)
        with self.assertRaises(ValueError):
            guard.validate_layout(ROOT / 'partitions/v2/16m.csv', SDK)
        cmake = (ROOT / 'main/CMakeLists.txt').read_text()
        self.assertLess(cmake.index('validate_wall_e_partitions.py'), cmake.index('nvs_create_partition_image(nvs'))

    def test_preservation_packaging_never_merges_or_zips(self):
        build_spec = importlib.util.spec_from_file_location('wall_e_builder', ROOT / 'scripts/build.py')
        builder = importlib.util.module_from_spec(build_spec)
        build_spec.loader.exec_module(builder)
        with patch.object(builder, 'merge_bin') as merge, patch.object(builder, 'zip_bin') as zip_image:
            builder._package_build('wall-e-s3-test', '2.5.2', False, False, True)
            with self.assertRaises(ValueError):
                builder._package_build('wall-e-s3-test', '2.5.2', False, True, True)
            merge.assert_not_called()
            zip_image.assert_not_called()
            builder._package_build('other-board', '2.5.2', False, True, False)
            merge.assert_called_once_with(False)
            zip_image.assert_called_once_with('other-board', '2.5.2')
        config = json.loads((ROOT / 'main/boards/wall-e-s3/config.json').read_text())
        self.assertTrue(config['builds'][0]['preserve_partition_holes'])

    def load_table(self):
        self.assertTrue(CSV.is_file(), 'Dedicated preservation partition table is missing')
        table = part.PartitionTable.from_csv(CSV.read_text(encoding='utf-8'))
        table.verify()
        table.verify_size_fits(0x1000000)
        return table

    def test_complete_layout_and_readonly_archive(self):
        table = self.load_table()
        actual = {p.name: (p.type, p.subtype, p.offset, p.size, p.readonly) for p in table}
        self.assertEqual(actual, {
            'nvs_legacy': (1, 2, 0x9000, 0x5000, True),
            'otadata': (1, 0, 0xE000, 0x2000, False),
            'phy_init': (1, 1, 0x10000, 0x1000, False),
            'nvs': (1, 2, 0x11000, 0xF000, False),
            'ota_0': (0, 0x10, 0x20000, 0x3F0000, False),
            'ota_1': (0, 0x11, 0x410000, 0x3F0000, False),
            'assets': (1, 0x82, 0x800000, 0x800000, False),
        })

    def test_ota_sector_cannot_overlap_legacy(self):
        table = self.load_table()
        legacy = next(p for p in table if p.name == 'nvs_legacy')
        ota = next(p for p in table if p.name == 'otadata')
        self.assertEqual(legacy.offset + legacy.size, ota.offset)
        bad = CSV.read_text().replace('0xE000', '0xD000')
        with self.assertRaises(part.InputError):
            candidate = part.PartitionTable.from_csv(bad)
            candidate.verify()

    def test_variant_selects_preservation_layout(self):
        config = json.loads((ROOT / 'main/boards/wall-e-s3/config.json').read_text())
        self.assertEqual(config['builds'][0]['name'], 'wall-e-s3-n16r8-st7789-240x240-nvs-preserve')
        self.assertIn('CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions/v2/wall-e-s3-nvs-preserve-16m.csv"',
                      config['builds'][0]['sdkconfig_append'])

    def test_runtime_seed_has_no_migrated_user_data(self):
        seed = ROOT / 'main/boards/wall-e-s3/nvs_initial.csv'
        self.assertTrue(seed.is_file(), 'Fresh runtime NVS seed is missing')
        rows = list(csv.DictReader(io.StringIO(seed.read_text(encoding='utf-8'))))
        self.assertEqual(rows, [
            {'key': 'walle_meta', 'type': 'namespace', 'encoding': '', 'value': ''},
            {'key': 'layout', 'type': 'data', 'encoding': 'u32', 'value': '1'},
        ])


if __name__ == '__main__':
    unittest.main()

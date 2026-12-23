"""Reject a WALL-E table that could place build payloads over the legacy archive."""
import importlib.util
import sys
from pathlib import Path


def validate_layout(csv_path, idf_path):
    spec = importlib.util.spec_from_file_location(
        'wall_e_partition_sdk', Path(idf_path) / 'components/partition_table/gen_esp32part.py')
    sdk = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(sdk)
    table = sdk.PartitionTable.from_csv(Path(csv_path).read_text(encoding='utf-8'))
    table.verify()
    table.verify_size_fits(0x1000000)
    actual = [(p.name, p.type, p.subtype, p.offset, p.size, p.readonly) for p in table]
    expected = [
        ('nvs_legacy', 1, 2, 0x9000, 0x5000, True),
        ('otadata', 1, 0, 0xE000, 0x2000, False),
        ('phy_init', 1, 1, 0x10000, 0x1000, False),
        ('nvs', 1, 2, 0x11000, 0xF000, False),
        ('ota_0', 0, 0x10, 0x20000, 0x3F0000, False),
        ('ota_1', 0, 0x11, 0x410000, 0x3F0000, False),
        ('assets', 1, 0x82, 0x800000, 0x800000, False),
    ]
    if actual != expected:
        raise ValueError('WALL-E requires the complete approved NVS-preservation layout; refusing image registration')


if __name__ == '__main__':
    validate_layout(sys.argv[1], sys.argv[2])

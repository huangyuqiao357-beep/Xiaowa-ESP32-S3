"""Generate review-only first-install/upgrade inventories; never opens a device."""
import hashlib
import json
from pathlib import Path
import sys

LAYOUT = [('bootloader/bootloader.bin',0x0,0x8000),
          ('partition_table/partition-table.bin',0x8000,0x1000),
          ('ota_data_initial.bin',0xE000,0x2000),
          ('nvs.bin',0x11000,0xF000),
          ('xiaozhi.bin',0x20000,0x3F0000),
          ('generated_assets.bin',0x800000,0x800000)]


def build_manifests(build_directory):
    root=Path(build_directory).resolve()
    args=json.loads((root/'flasher_args.json').read_text(encoding='utf-8'))
    if args['flash_settings'] != dict(flash_mode='dio',flash_freq='80m',flash_size='16MB'):
        raise ValueError('Flash parameters differ from approved build')
    mapping={int(k,0):v.replace('\\','/') for k,v in args['flash_files'].items()}
    if 0x11000 in mapping or 'nvs.bin' in mapping.values():
        raise ValueError('Default flash target must not write runtime NVS')
    expected={address:name for name,address,_ in LAYOUT if name!='nvs.bin'}
    if mapping!=expected:
        raise ValueError('Unexpected default file/address mapping')
    files=[]
    for name,address,limit in LAYOUT:
        p=(root/name).resolve()
        if not p.is_relative_to(root):
            raise ValueError('Payload escaped build directory')
        data=p.read_bytes()
        if not data or len(data)>limit:
            raise ValueError('Invalid size: '+name)
        if name=='nvs.bin' and len(data)!=0xF000:
            raise ValueError('Invalid runtime NVS seed size')
        end=address+((len(data)+4095)//4096)*4096
        if address<0xE000 and end>0x9000:
            raise ValueError('Legacy NVS overlap')
        files.append(dict(file=name,path=str(p),address=hex(address),bytes=len(data),
                          sha256=hashlib.sha256(data).hexdigest(),sector_start=address,sector_end=end))
    common=dict(board='wall-e-s3',flash_settings=args['flash_settings'],
                partition_table_sha256=files[1]['sha256'],review_only=True,
                execution_or_device_access=False,legacy_nvs_range='0x9000..0xDFFF')
    first=dict(common,kind='FIRST_INSTALL_ONLY',first_install_only=True,
               warning='Writes fresh runtime NVS; never use for an already provisioned device',files=files)
    upgrade_files=[p for p in files if p['file'] in {'xiaozhi.bin','generated_assets.bin'}]
    upgrade=dict(common,kind='UPGRADE_REVIEW_ONLY',preserve_runtime_nvs=True,
                 requires_same_partition_layout=True,requires_manual_app_slot_review=True,
                 warning='Review active/target app slot before execution; no OTA metadata, bootloader or NVS writes',
                 files=upgrade_files)
    return first,upgrade


if __name__=='__main__':
    root=Path(sys.argv[1]).resolve()
    first,upgrade=build_manifests(root)
    for name,value in [('wall-e-first-install.json',first),('wall-e-upgrade.json',upgrade)]:
        (root/name).write_text(json.dumps(value,indent=2),encoding='utf-8')

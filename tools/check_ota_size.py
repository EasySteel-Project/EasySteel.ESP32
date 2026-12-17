"""Report firmware image usage against the smallest OTA application slot."""

import argparse
from pathlib import Path
from struct import Struct, error as StructError


PARTITION_ENTRY = Struct("<HBBII16sI")
PARTITION_MAGIC = 0x50AA
PARTITION_TABLE_END = (0xEBEB, 0xFFFF)  # MD5 record or erased entry.
APP_TYPE = 0x00
FIRST_OTA_SUBTYPE = 0x10
LAST_OTA_SUBTYPE = 0x1F
WARNING_PERCENT = 90


def smallest_ota_slot(partition_table):
    slot_sizes = []
    for magic, kind, subtype, _, size, _, _ in PARTITION_ENTRY.iter_unpack(partition_table):
        if magic in PARTITION_TABLE_END:
            break
        if magic != PARTITION_MAGIC:
            raise ValueError(f"Invalid partition entry magic: {magic:#06x}")
        if kind == APP_TYPE and FIRST_OTA_SUBTYPE <= subtype <= LAST_OTA_SUBTYPE:
            slot_sizes.append(size)

    if not slot_sizes or min(slot_sizes) == 0:
        raise ValueError("Partition table has no usable OTA application slots")
    return min(slot_sizes)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build_dir", type=Path)
    args = parser.parse_args()

    try:
        image_size = (args.build_dir / "firmware.bin").stat().st_size
        slot_size = smallest_ota_slot((args.build_dir / "partitions.bin").read_bytes())
    except (OSError, ValueError, StructError) as error:
        parser.exit(1, f"Unable to check OTA flash usage: {error}\n")

    usage = f"OTA flash usage: {image_size:,} / {slot_size:,} bytes ({image_size / slot_size:.2%})"
    print(usage)
    if image_size * 100 >= slot_size * WARNING_PERCENT:
        print(f"::warning title=OTA flash usage::{usage} (warning threshold: {WARNING_PERCENT}%)")


if __name__ == "__main__":
    main()

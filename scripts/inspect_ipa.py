"""Offline, bounded inspection of a small asset-free device IPA; never extracts.

PASS means the static checks below passed. It does not authenticate an Apple
signature, prove no copyrighted content/JIT dependency, or prove device launch.
ZIP64, multi-disk ZIP, fat Mach-O and legacy platform commands are unsupported.
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import plistlib
import re
import stat
import struct
import zipfile
import zlib
from xml.parsers.expat import ExpatError

from local_report import write_report

MAX_IPA = 64 * 1024 * 1024
MAX_MEMBER = 32 * 1024 * 1024
MAX_TOTAL = 128 * 1024 * 1024
MAX_PLIST = 1024 * 1024
MAX_SIGNATURE = 4 * 1024 * 1024
MAX_ENTRIES = 256
MAX_DIRECTORY = 1024 * 1024
MAX_RATIO = 200
ARM64 = 0x0100000C
MH_EXECUTE = 2
LC_SEGMENT_64 = 0x19
LC_CODE_SIGNATURE = 0x1D
LC_BUILD_VERSION = 0x32
IOS_PLATFORM = 2
CS_SUPERBLOB = 0xFADE0CC0
CS_ENTITLEMENTS = 0xFADE7171
CS_DER_ENTITLEMENTS = 0xFADE7172
FORBIDDEN_ENTITLEMENTS = frozenset({
    "com.apple.security.cs.allow-jit",
    "com.apple.security.cs.allow-unsigned-executable-memory",
    "com.apple.security.cs.disable-executable-page-protection",
    "com.apple.security.cs.allow-dyld-environment-variables",
    "dynamic-codesigning",
})
EXECUTABLE_MAGICS = {
    b"\xcf\xfa\xed\xfe", b"\xfe\xed\xfa\xcf", b"\xce\xfa\xed\xfe",
    b"\xfe\xed\xfa\xce", b"\xca\xfe\xba\xbe", b"\xbe\xba\xfe\xca",
    b"\xca\xfe\xba\xbf", b"\xbf\xba\xfe\xca", b"\x7fELF",
}
GAME_SIGNATURES = ((0, b"FSYS"), (0, b"RVZ\x01"), (0, b"WBFS"),
                   (0, b"BCH\x00"), (0, b"CRAG"), (0, b"GARC"),
                   (0x18, b"\x5d\x1c\x9e\xa3"), (0x1C, b"\xc2\x33\x9f\x3d"),
                   (0x100, b"NCSD"), (0x100, b"NCCH"))


class InspectionError(ValueError):
    """A stable error code; never include untrusted contents in diagnostics."""


def require(condition, code):
    if not condition:
        raise InspectionError(code)


def safe_name(name, *, directory=False):
    require(isinstance(name, str) and 0 < len(name) <= 512, "ZIP_PATH_INVALID")
    require(re.fullmatch(r"[A-Za-z0-9_./ +@-]+", name) is not None, "ZIP_PATH_INVALID")
    clean = name[:-1] if directory and name.endswith("/") else name
    require(not clean.startswith("/") and all(p not in {"", ".", ".."} for p in clean.split("/")),
            "ZIP_PATH_INVALID")
    return clean


@dataclass(frozen=True)
class Member:
    name: str
    directory: bool
    size: int
    compressed: int
    offset: int
    flags: int
    method: int
    raw_name: bytes


def preflight_zip(stream, size):
    """Validate EOCD and bounded central/local headers before ZipFile allocates."""
    require(22 <= size <= MAX_IPA, "IPA_SIZE_LIMIT")
    stream.seek(0)
    require(stream.read(4) == b"PK\x03\x04", "ZIP_PREFIX_INVALID")
    tail_size = min(size, 65557)
    stream.seek(size - tail_size)
    tail = stream.read(tail_size)
    where = tail.rfind(b"PK\x05\x06")
    require(where >= 0 and where + 22 <= len(tail), "ZIP_EOCD_MISSING")
    _, disk, cd_disk, count_disk, count, cd_size, cd_offset, comment_size = struct.unpack_from("<4s4H2LH", tail, where)
    require(where + 22 + comment_size == len(tail), "ZIP_TRAILING_OR_TRUNCATED")
    require(disk == cd_disk == 0 and count_disk == count, "ZIP_MULTIDISK_UNSUPPORTED")
    require(count not in {0, 0xFFFF} and cd_size != 0xFFFFFFFF and cd_offset != 0xFFFFFFFF,
            "ZIP64_OR_EMPTY_UNSUPPORTED")
    require(count <= MAX_ENTRIES and 46 * count <= cd_size <= MAX_DIRECTORY, "ZIP_DIRECTORY_LIMIT")
    eocd_offset = size - tail_size + where
    require(cd_offset + cd_size == eocd_offset, "ZIP_DIRECTORY_RANGE")
    stream.seek(cd_offset)
    central = stream.read(cd_size)
    require(len(central) == cd_size, "ZIP_DIRECTORY_TRUNCATED")
    members, names, ranges = [], set(), []
    cursor = total = 0
    for _ in range(count):
        require(cursor + 46 <= len(central), "ZIP_DIRECTORY_TRUNCATED")
        row = struct.unpack_from("<4s6H3L5H2L", central, cursor)
        require(row[0] == b"PK\x01\x02", "ZIP_DIRECTORY_SIGNATURE")
        flags, method, compressed, expanded = row[3], row[4], row[8], row[9]
        name_size, extra_size, note_size, start_disk, attrs, offset = row[10], row[11], row[12], row[13], row[15], row[16]
        require(start_disk == 0 and offset != 0xFFFFFFFF, "ZIP64_OR_MULTIDISK_UNSUPPORTED")
        require(name_size <= 512 and extra_size <= 4096 and note_size <= 1024, "ZIP_METADATA_LIMIT")
        end = cursor + 46 + name_size + extra_size + note_size
        require(end <= len(central), "ZIP_DIRECTORY_TRUNCATED")
        raw = central[cursor + 46:cursor + 46 + name_size]
        try:
            name = raw.decode("utf-8" if flags & 0x800 else "cp437")
        except UnicodeDecodeError:
            raise InspectionError("ZIP_PATH_ENCODING") from None
        directory = name.endswith("/")
        canonical = safe_name(name, directory=directory).casefold()
        require(canonical not in names, "ZIP_DUPLICATE_OR_CASE_COLLISION")
        names.add(canonical)
        require(not flags & ~0x80E and not flags & 1, "ZIP_ENCRYPTION_OR_FLAGS_UNSUPPORTED")
        require(method in {zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED}, "ZIP_METHOD_UNSUPPORTED")
        kind = stat.S_IFMT(attrs >> 16)
        require(kind in {0, stat.S_IFREG, stat.S_IFDIR}, "ZIP_LINK_OR_SPECIAL_FILE")
        require(not directory or (expanded == 0 and compressed <= 16), "ZIP_DIRECTORY_PAYLOAD")
        require(kind == 0 or (kind == stat.S_IFDIR) == directory, "ZIP_FILE_TYPE_MISMATCH")
        require(expanded <= MAX_MEMBER and compressed <= MAX_IPA, "ZIP_MEMBER_LIMIT")
        require(expanded <= max(compressed, 1) * MAX_RATIO, "ZIP_EXPANSION_RATIO")
        total += expanded
        require(total <= MAX_TOTAL, "ZIP_TOTAL_LIMIT")
        stream.seek(offset)
        local = stream.read(30)
        require(len(local) == 30, "ZIP_LOCAL_TRUNCATED")
        lr = struct.unpack("<4s5H3L2H", local)
        require(lr[0] == b"PK\x03\x04" and lr[2] == flags and lr[3] == method, "ZIP_LOCAL_MISMATCH")
        require(lr[9] == name_size and lr[10] <= 4096, "ZIP_LOCAL_METADATA_LIMIT")
        require(stream.read(name_size) == raw, "ZIP_LOCAL_NAME_MISMATCH")
        data_start = offset + 30 + name_size + lr[10]
        data_end = data_start + compressed
        require(0 <= offset < data_start <= data_end <= cd_offset, "ZIP_LOCAL_RANGE")
        require(all(data_end <= start or offset >= stop for start, stop in ranges), "ZIP_MEMBER_OVERLAP")
        ranges.append((offset, data_end))
        members.append(Member(name, directory, expanded, compressed, offset, flags, method, raw))
        cursor = end
    require(cursor == len(central), "ZIP_DIRECTORY_COUNT_MISMATCH")
    return members


def parse_plist(data):
    require(len(data) <= MAX_PLIST and b"<!ENTITY" not in data.upper(), "PLIST_LIMIT_OR_ENTITY")
    try:
        value = plistlib.loads(data)
    except (ValueError, TypeError, OverflowError, plistlib.InvalidFileException, ExpatError, RecursionError):
        raise InspectionError("PLIST_INVALID") from None
    require(isinstance(value, dict), "PLIST_NOT_DICTIONARY")
    return value


def version_tuple(value):
    require(isinstance(value, str) and re.fullmatch(r"[0-9]{1,3}(?:\.[0-9]{1,3}){0,2}", value), "VERSION_INVALID")
    parts = tuple(int(p) for p in value.split("."))
    require(all(p <= 255 for p in parts), "VERSION_INVALID")
    return (parts + (0, 0))[:3]


def packed_version(value):
    return (value >> 16, (value >> 8) & 255, value & 255)


def inspect_codesign(data):
    require(12 <= len(data) <= MAX_SIGNATURE, "CODESIGN_SIZE")
    magic, length, count = struct.unpack_from(">III", data)
    require(magic == CS_SUPERBLOB and 12 + count * 8 <= length <= len(data) and count <= 64,
            "CODESIGN_SUPERBLOB_INVALID")
    require(not any(data[length:]), "CODESIGN_TRAILING_DATA")
    slots, ranges, xml_count, der = set(), [], 0, False
    for i in range(count):
        slot, offset = struct.unpack_from(">II", data, 12 + i * 8)
        require(slot not in slots, "CODESIGN_DUPLICATE_SLOT")
        slots.add(slot)
        require(12 + count * 8 <= offset <= length - 8, "CODESIGN_BLOB_RANGE")
        blob_magic, blob_size = struct.unpack_from(">II", data, offset)
        require(blob_size >= 8 and offset + blob_size <= length, "CODESIGN_BLOB_RANGE")
        require(all(offset + blob_size <= start or offset >= stop for start, stop in ranges), "CODESIGN_BLOB_OVERLAP")
        ranges.append((offset, offset + blob_size))
        if blob_magic == CS_ENTITLEMENTS:
            require(slot == 5, "CODESIGN_ENTITLEMENTS_SLOT")
            xml_count += 1
            require(xml_count == 1, "CODESIGN_DUPLICATE_ENTITLEMENTS")
            entitlements = parse_plist(data[offset + 8:offset + blob_size])
            require(all(isinstance(key, str) for key in entitlements), "ENTITLEMENTS_INVALID")
            require(not any(entitlements.get(key, False) not in (False, None) for key in FORBIDDEN_ENTITLEMENTS),
                    "FORBIDDEN_DYNAMIC_CODE_ENTITLEMENT")
        if blob_magic == CS_DER_ENTITLEMENTS:
            der = True
    return {"xml_entitlements": "INSPECTED" if xml_count else "ABSENT",
            "der_entitlements": "PRESENT_NOT_VERIFIED" if der else "ABSENT",
            "forbidden_xml_entitlements": "NOT_FOUND" if xml_count else "NOT_VERIFIED",
            "authenticity": "NOT_VERIFIED"}


def inspect_macho(data, minimum_os):
    require(len(data) >= 32 and data[:4] == b"\xcf\xfa\xed\xfe", "MACHO_THIN64_LE_REQUIRED")
    magic, cpu, subtype, filetype, count, commands_size, flags, reserved = struct.unpack_from("<8I", data)
    require(cpu == ARM64 and filetype == MH_EXECUTE, "MACHO_ARM64_EXECUTABLE_REQUIRED")
    require(0 < count <= 512 and count * 8 <= commands_size <= 1024 * 1024 and 32 + commands_size <= len(data),
            "MACHO_COMMAND_LIMIT")
    cursor, command_end = 32, 32 + commands_size
    build, signature, segments, executable_segments = None, None, 0, 0
    for _ in range(count):
        require(cursor + 8 <= command_end, "MACHO_COMMAND_TRUNCATED")
        command, size = struct.unpack_from("<II", data, cursor)
        require(size >= 8 and size % 8 == 0 and cursor + size <= command_end, "MACHO_COMMAND_RANGE")
        if command == LC_SEGMENT_64:
            require(size >= 72, "MACHO_SEGMENT_TRUNCATED")
            row = struct.unpack_from("<II16sQQQQiiII", data, cursor)
            vm_size, fileoff, filesize, maxprot, initprot, sections = row[4], row[5], row[6], row[7], row[8], row[9]
            require(size == 72 + sections * 80 and sections <= 1024, "MACHO_SECTIONS_RANGE")
            require(fileoff + filesize <= len(data) and filesize <= vm_size, "MACHO_SEGMENT_RANGE")
            require(not ((maxprot & 6) == 6 or (initprot & 6) == 6), "MACHO_WRITABLE_EXECUTABLE_SEGMENT")
            require((initprot & ~maxprot) == 0, "MACHO_SEGMENT_PROTECTION")
            segments += 1
            executable_segments += bool(initprot & 4)
        elif command == LC_BUILD_VERSION:
            require(size >= 24 and build is None, "MACHO_BUILD_VERSION_INVALID")
            _, _, platform, minimum, sdk, tools = struct.unpack_from("<6I", data, cursor)
            require(size == 24 + tools * 8 and tools <= 64, "MACHO_BUILD_VERSION_INVALID")
            require(platform == IOS_PLATFORM, "MACHO_IOS_DEVICE_PLATFORM_REQUIRED")
            require(packed_version(minimum) > (0, 0, 0) and minimum_os >= packed_version(minimum), "MACHO_MIN_OS_MISMATCH")
            build = {"platform": "iOS_DEVICE", "minimum_os": ".".join(map(str, packed_version(minimum))),
                     "sdk": ".".join(map(str, packed_version(sdk)))}
        elif command == LC_CODE_SIGNATURE:
            require(size == 16 and signature is None, "MACHO_CODESIGN_COMMAND_INVALID")
            _, _, offset, length = struct.unpack_from("<4I", data, cursor)
            require(command_end <= offset and 0 < length <= MAX_SIGNATURE and offset + length <= len(data),
                    "MACHO_CODESIGN_RANGE")
            signature = (offset, length)
        cursor += size
    require(cursor == command_end, "MACHO_COMMAND_COUNT_MISMATCH")
    require(build is not None, "MACHO_BUILD_PLATFORM_NOT_VERIFIED")
    require(segments > 0 and executable_segments > 0, "MACHO_EXECUTABLE_SEGMENT_MISSING")
    signed = {"state": "UNSIGNED", "authenticity": "NOT_VERIFIED", "forbidden_xml_entitlements": "NOT_VERIFIED"}
    if signature:
        offset, length = signature
        signed = dict(inspect_codesign(data[offset:offset + length]), state="PRESENT_NOT_VERIFIED")
    return {"architecture": "arm64", "filetype": "MH_EXECUTE", "segments": segments,
            "writable_executable_segments": 0, "build": build, "signature": signed}


def read_member(archive, member, *, keep=False):
    digest, head, collected, total = hashlib.sha256(), bytearray(), bytearray(), 0
    with archive.open(member.name) as stream:
        while chunk := stream.read(64 * 1024):
            total += len(chunk)
            require(total <= member.size and total <= MAX_MEMBER, "ZIP_MEMBER_LIMIT")
            digest.update(chunk)
            if len(head) < 512:
                head.extend(chunk[:512 - len(head)])
            if keep:
                collected.extend(chunk)
    require(total == member.size, "ZIP_MEMBER_SIZE_MISMATCH")
    return bytes(collected), bytes(head), digest.hexdigest()


def inspect_ipa(path: Path, *, allowed_resources=(), expected_bundle_id=None):
    result = {"schema_version": 1, "scope": "STATIC_IPA_INSPECTION_ONLY", "status": "FAIL",
              "signature_authenticity": "NOT_VERIFIED", "device_install": "NOT_VERIFIED",
              "device_launch": "NOT_VERIFIED", "jit_dependency": "NOT_VERIFIED",
              "copyrighted_asset_semantics": "NOT_VERIFIED", "errors": []}
    try:
        resources = {safe_name(value) for value in allowed_resources}
        require(all(not value.endswith("/") for value in resources), "RESOURCE_PATH_INVALID")
        with Path(path).open("rb") as source:
            before = os.fstat(source.fileno())
            result["source_bytes"] = before.st_size
            require(before.st_size <= MAX_IPA, "IPA_SIZE_LIMIT")
            digest = hashlib.sha256()
            while chunk := source.read(1024 * 1024):
                digest.update(chunk)
            result["sha256"] = digest.hexdigest()
            members = preflight_zip(source, before.st_size)
            infos = [m for m in members if re.fullmatch(r"Payload/[^/]+\.app/Info\.plist", m.name)]
            require(len(infos) == 1, "ONE_APP_INFO_REQUIRED")
            info_member = infos[0]
            require(info_member.size <= MAX_PLIST, "PLIST_SIZE_LIMIT")
            bundle_root = info_member.name[:-len("Info.plist")]
            with zipfile.ZipFile(source) as archive:
                require(len(archive.infolist()) == len(members), "ZIP_ENTRY_COUNT_MISMATCH")
                info_data, _, _ = read_member(archive, info_member, keep=True)
                info = parse_plist(info_data)
                identifier, executable = info.get("CFBundleIdentifier"), info.get("CFBundleExecutable")
                require(isinstance(identifier, str) and re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9.-]{1,199}", identifier),
                        "BUNDLE_IDENTIFIER_INVALID")
                require(expected_bundle_id is None or identifier == expected_bundle_id, "BUNDLE_IDENTIFIER_MISMATCH")
                require(isinstance(executable, str) and re.fullmatch(r"[A-Za-z0-9_ -][A-Za-z0-9_. -]{0,79}", executable)
                        and executable not in {".", ".."}, "EXECUTABLE_NAME_INVALID")
                require(info.get("CFBundlePackageType") == "APPL", "BUNDLE_PACKAGE_TYPE_INVALID")
                require(info.get("CFBundleSupportedPlatforms") == ["iPhoneOS"], "PLIST_IOS_PLATFORM_REQUIRED")
                require(isinstance(info.get("UIDeviceFamily"), list) and 1 in info["UIDeviceFamily"], "IPHONE_FAMILY_REQUIRED")
                minimum = version_tuple(info.get("MinimumOSVersion"))
                version_tuple(info.get("CFBundleShortVersionString"))
                version_tuple(info.get("CFBundleVersion"))
                executable_path = bundle_root + executable
                allowed = {info_member.name, executable_path, bundle_root + "PkgInfo",
                           bundle_root + "embedded.mobileprovision", bundle_root + "_CodeSignature/CodeResources"}
                allowed.update(bundle_root + name for name in resources)
                inventory, macho = [], None
                for member in members:
                    if member.directory:
                        require(any(name.startswith(member.name) for name in allowed), "UNEXPECTED_DIRECTORY")
                        continue
                    require(member.name in allowed, "UNEXPECTED_PACKAGE_ENTRY")
                    data, head, checksum = read_member(archive, member, keep=member.name == executable_path)
                    require(not any(head[offset:offset + len(magic)] == magic for offset, magic in GAME_SIGNATURES),
                            "GAME_ASSET_SIGNATURE")
                    if member.name == executable_path:
                        require(macho is None, "REPEATED_EXECUTABLE")
                        macho = inspect_macho(data, minimum)
                    else:
                        require(head[:4] not in EXECUTABLE_MAGICS and head[:2] != b"MZ", "UNEXPECTED_EXECUTABLE")
                    inventory.append({"path": member.name, "bytes": member.size, "sha256": checksum})
                require(macho is not None, "EXECUTABLE_MISSING")
                require(all(bundle_root + name in {m.name for m in members} for name in resources), "EXPECTED_RESOURCE_MISSING")
            after = os.fstat(source.fileno())
            require((before.st_size, before.st_mtime_ns) == (after.st_size, after.st_mtime_ns), "SOURCE_CHANGED_DURING_INSPECTION")
        result.update(status="PASS", package_allowlist="PASS", member_count=len(members),
                      bundle={"identifier": identifier, "executable": executable,
                              "name": info.get("CFBundleName"), "display_name": info.get("CFBundleDisplayName"),
                              "version": info["CFBundleShortVersionString"], "build": info["CFBundleVersion"],
                              "minimum_os": info["MinimumOSVersion"]}, macho=macho, inventory=inventory,
                      provisioning_profile="PRESENT_NOT_VERIFIED" if bundle_root + "embedded.mobileprovision" in allowed
                      and any(m.name == bundle_root + "embedded.mobileprovision" for m in members) else "ABSENT")
    except InspectionError as error:
        result["errors"].append(str(error))
    except (OSError, zipfile.BadZipFile, NotImplementedError, RuntimeError, struct.error, EOFError, zlib.error):
        result["errors"].append("READ_OR_ARCHIVE_INVALID")
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ipa", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--expected-bundle-id")
    parser.add_argument("--allow-resource", action="append", default=[], help="exact path inside app, no glob")
    args = parser.parse_args(argv)
    report = inspect_ipa(args.ipa, allowed_resources=args.allow_resource, expected_bundle_id=args.expected_bundle_id)
    try:
        write_report(args.output, report, report_type="ipa_static_inspection", inputs=[args.ipa])
    except (OSError, ValueError, json.JSONDecodeError):
        print("BLOCKED: diagnostic output rejected")
        return 2
    print(json.dumps({"status": report["status"], "errors": report["errors"],
                      "signature_authenticity": "NOT_VERIFIED", "device_launch": "NOT_VERIFIED"}))
    return 0 if report["status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())

import argparse
import hashlib
import json
import lzma
import struct
import subprocess
from pathlib import Path

from build import LZMA_FILTER, PortableExecutable, read_resource, require, transform


def verify(directory):
    manifest_path = directory / "build-manifest.json"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    executable = directory / "Matrixdesk.exe"
    data = executable.read_bytes()
    require(hashlib.sha256(data).hexdigest() == manifest["output_sha256"], "Output identity mismatch")
    size = manifest["compressed_bytes"]
    compressed = transform(data[0x3400:0x3400 + size])
    payload = lzma.decompress(compressed[5:], format=lzma.FORMAT_RAW,
                             filters=[{"id": lzma.FILTER_X86}, LZMA_FILTER])
    require(hashlib.sha256(payload).hexdigest() == manifest["payload_sha256"], "Decoded payload mismatch")
    pe = PortableExecutable(payload)
    for patch in manifest["patches"]:
        rva = int(patch["rva"], 16)
        expected = bytes.fromhex(patch["after"])
        offset = pe.offset(rva)
        require(payload[offset:offset + len(expected)] == expected, f"Patch verification failed at {rva:x}")
    extension = manifest["extension"]
    entry = int(extension["entry_rva"], 16)
    entry_offset = pe.offset(entry)
    target = entry + 5 + struct.unpack_from("<i", payload, entry_offset + 1)[0]
    require(payload[entry_offset] == 0xE9 and target == int(extension["stub_rva"], 16),
            "Invalid UI initialization trampoline")
    imports, _ = pe.directory(1)
    cursor = pe.offset(imports)
    found_ui = False
    while any(payload[cursor:cursor + 20]):
        lookup, _, _, name_rva, iat = struct.unpack_from("<IIIII", payload, cursor)
        name_offset = pe.offset(name_rva)
        name = payload[name_offset:payload.index(0, name_offset)].decode("ascii")
        if name == "MatrixUi.dll":
            require(lookup != 0 and iat == int(extension["iat_rva"], 16), "Invalid MatrixUi import")
            found_ui = True
        cursor += 20
    require(found_ui, "MatrixUi import is missing")
    project = Path(__file__).resolve().parents[1]
    icon = (project / "assets" / "matrixdesk.ico").read_bytes()
    outer = PortableExecutable(data)
    count = struct.unpack_from("<H", icon, 4)[0]
    for index in range(count):
        size, offset = struct.unpack_from("<II", icon, 6 + index * 16 + 8)
        require(read_resource(outer, 3, index + 1) == icon[offset:offset + size], "Embedded icon mismatch")
    for identifier in (1000, 1001):
        require(struct.unpack_from("<H", read_resource(outer, 14, identifier), 4)[0] == count,
                "Icon group variant count mismatch")
    version_info = read_resource(outer, 16, 1)
    require(("Matrixdesk\0").encode("utf-16le") in version_info and
            (manifest["branding"]["project_version"] + "\0").encode("utf-16le") in version_info,
            "Project version metadata mismatch")
    process = subprocess.run([str(executable), "--version"], capture_output=True, text=True, timeout=20)
    require(process.returncode == 0 and process.stdout.strip() == "9.8.5",
            f"Startup check failed: exit={process.returncode}, stdout={process.stdout!r}")
    manifest["validation"]["decoded_patches"] = True
    manifest["validation"]["extension_import_and_trampoline"] = True
    manifest["validation"]["embedded_icon_and_project_version"] = True
    manifest["validation"]["runtime_version"] = process.stdout.strip()
    manifest["validation"]["runtime"] = "CLI startup passed; UI and session checks are recorded separately"
    manifest_path.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print(json.dumps(manifest["validation"]))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Validate a Matrixdesk build")
    parser.add_argument("--output", required=True, type=Path)
    arguments = parser.parse_args()
    verify(arguments.output.resolve())

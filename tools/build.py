import argparse
import ctypes
import hashlib
import json
import lzma
import struct
from pathlib import Path

SOURCE_SHA256 = "b25c0cbf0bf56431a3f1df99b7bc3bea4434533a7b4a93a93a51cce6c2955790"
LZMA_FILTER = {"id": lzma.FILTER_LZMA1, "dict_size": 0x4000000, "lc": 3, "lp": 0, "pb": 2}
ORIGINAL_COMPRESSED_SIZE = 0x83A81D
ORIGINAL_PAYLOAD_SIZE = 0x1DDD600
PATCHES = [
    (0x9ACD77, "85f6", "eb59", "local session duration comparison"),
    (0x9F9C54, "00879303", "00000000", "session duration conversion"),
    (0x9F9BC9, "2bf0", "31f6", "countdown low word"),
    (0x9F9BCB, "1bca", "31c9", "countdown high word"),
    (0x952541, "8ac3", "b001", "session banner visibility adapter"),
    (0x9525A1, "8ac3", "b001", "free banner visibility adapter"),
    (0x9F91D1, "8ac3", "b001", "free banner visibility getter"),
    (0x9F9B71, "8ac3", "b001", "session banner visibility getter"),
    (0x7A2489, "85db", "31db", "News header, cards and layout group"),
    (0x796142, "84db", "32db", "disable home onboarding tutorial cards"),
    (0x970A14, "8b0083f8ff741d", "b8010000009090", "dark theme in classic interface"),
    (0xC08C0E, "8b0083f8ff0f848f000000", "b801000000909090909090", "dark theme in theme manager"),
]


def require(condition, message):
    if not condition:
        raise ValueError(message)


def align(value, alignment):
    return (value + alignment - 1) & ~(alignment - 1)


def transform(data):
    result = bytearray(data)
    state = 0x38B2
    for index in range(len(result)):
        state = (state * 0x19660D + 0x3C6EF35F) & 0xFFFFFFFF
        result[index] ^= (state >> 12) & 0xFF
    return result


class PortableExecutable:
    def __init__(self, data):
        self.data = data
        self.pe = struct.unpack_from("<I", data, 0x3C)[0]
        require(data[:2] == b"MZ" and data[self.pe:self.pe + 4] == b"PE\0\0", "Invalid PE image")
        self.optional = self.pe + 24
        require(struct.unpack_from("<H", data, self.optional)[0] == 0x10B, "Expected x86 PE32")
        self.table = self.optional + struct.unpack_from("<H", data, self.pe + 20)[0]
        self.count = struct.unpack_from("<H", data, self.pe + 6)[0]

    def section(self, index):
        return struct.unpack_from("<8sIIIIIIHHI", self.data, self.table + index * 40)

    def offset(self, rva):
        headers = struct.unpack_from("<I", self.data, self.optional + 60)[0]
        if rva < headers:
            return rva
        for index in range(self.count):
            _, virtual_size, virtual_address, raw_size, raw_address, *_ = self.section(index)
            if virtual_address <= rva < virtual_address + max(virtual_size, raw_size):
                require(rva - virtual_address < raw_size, f"RVA {rva:x} is not file-backed")
                return raw_address + rva - virtual_address
        raise ValueError(f"Unmapped RVA {rva:x}")

    def directory(self, index):
        return struct.unpack_from("<II", self.data, self.optional + 96 + index * 8)


def decode_payload(original):
    compressed = transform(original[0x3400:0x3400 + ORIGINAL_COMPRESSED_SIZE])
    require(compressed[:5] == bytes.fromhex("5d00000004"), "Unexpected LZMA properties")
    filtered = lzma.LZMADecompressor(format=lzma.FORMAT_RAW, filters=[LZMA_FILTER]).decompress(compressed[5:])
    require(len(filtered) == ORIGINAL_PAYLOAD_SIZE, "Unexpected decompressed payload length")
    decoded = lzma.LZMADecompressor(format=lzma.FORMAT_RAW,
        filters=[{"id": lzma.FILTER_X86}, LZMA_FILTER]).decompress(compressed[5:])
    require(len(decoded) + 4 == len(filtered), "Unexpected BCJ decoder buffering")
    return bytearray(decoded + filtered[-4:])


def add_ui_extension(payload):
    pe = PortableExecutable(payload)
    entry_rva = 0x8FFD90
    entry_offset = pe.offset(entry_rva)
    stolen = bytes.fromhex("558bec6aff")
    require(payload[entry_offset:entry_offset + len(stolen)] == stolen, "Unexpected loader entry prologue")
    section_alignment = struct.unpack_from("<I", payload, pe.optional + 32)[0]
    file_alignment = struct.unpack_from("<I", payload, pe.optional + 36)[0]
    image_size = struct.unpack_from("<I", payload, pe.optional + 56)[0]
    new_rva = align(image_size, section_alignment)
    raw_offset = align(len(payload), file_alignment)
    raw_size = align(0x1000, file_alignment)
    headers_size = struct.unpack_from("<I", payload, pe.optional + 60)[0]
    require(pe.table + (pe.count + 1) * 40 <= headers_size, "No room for the extension section header")
    require(new_rva + raw_size < 0x1DFD600, "Extension exceeds the loader image reservation")
    import_rva, _ = pe.directory(1)
    import_offset = pe.offset(import_rva)
    descriptors = bytearray()
    cursor = import_offset
    while any(payload[cursor:cursor + 20]):
        descriptors += payload[cursor:cursor + 20]
        cursor += 20
    section = bytearray(raw_size)
    section[:len(descriptors)] = descriptors
    descriptor_offset = len(descriptors)
    metadata_end = align(descriptor_offset + 40, 16)
    lookup_offset, iat_offset = metadata_end, metadata_end + 8
    dll_offset, name_offset = metadata_end + 16, metadata_end + 32
    section[dll_offset:dll_offset + 13] = b"MatrixUi.dll\0"
    name = b"\0\0MatrixInit\0"
    section[name_offset:name_offset + len(name)] = name
    struct.pack_into("<IIIII", section, descriptor_offset,
                     new_rva + lookup_offset, 0, 0, new_rva + dll_offset, new_rva + iat_offset)
    struct.pack_into("<II", section, lookup_offset, new_rva + name_offset, 0)
    struct.pack_into("<II", section, iat_offset, new_rva + name_offset, 0)
    stub_offset = align(name_offset + len(name), 16)
    stub_rva = new_rva + stub_offset
    stub = bytearray(b"\x9c\x60\xe8\0\0\0\0\x58\x2d")
    stub += struct.pack("<I", stub_rva + 7)
    stub += b"\x50\xff\x90" + struct.pack("<I", new_rva + iat_offset)
    stub += b"\x83\xc4\x04\x61\x9d" + stolen
    return_displacement = entry_rva + len(stolen) - (stub_rva + len(stub) + 5)
    stub += b"\xe9" + struct.pack("<i", return_displacement)
    section[stub_offset:stub_offset + len(stub)] = stub
    payload[entry_offset:entry_offset + len(stolen)] = b"\xe9" + struct.pack("<i", stub_rva - entry_rva - 5)
    payload += bytes(raw_offset - len(payload)) + section
    struct.pack_into("<8sIIIIIIHHI", payload, pe.table + pe.count * 40,
                     b".matrix\0", raw_size, new_rva, raw_size, raw_offset, 0, 0, 0, 0, 0xE0000060)
    struct.pack_into("<H", payload, pe.pe + 6, pe.count + 1)
    struct.pack_into("<I", payload, pe.optional + 56, align(new_rva + raw_size, section_alignment))
    struct.pack_into("<II", payload, pe.optional + 96 + 8, new_rva, descriptor_offset + 40)
    struct.pack_into("<I", payload, pe.optional + 64, 0)
    return {"section_rva": hex(new_rva), "stub_rva": hex(stub_rva),
            "iat_rva": hex(new_rva + iat_offset), "entry_rva": hex(entry_rva),
            "wallpaper_fill_return_rva": "0x799710"}


def version_resource(version):
    parts = [int(part) for part in version.split(".")]
    require(len(parts) == 3 and all(0 <= part <= 65535 for part in parts), "Invalid project version")

    def block(key, value=b"", value_type=1, value_length=0, children=()):
        data = bytearray(struct.pack("<HHH", 0, value_length, value_type))
        data += (key + "\0").encode("utf-16le")
        data += bytes(align(len(data), 4) - len(data))
        data += value
        for child in children:
            data += bytes(align(len(data), 4) - len(data))
            data += child
        struct.pack_into("<H", data, 0, len(data))
        return bytes(data)

    strings = {
        "CompanyName": "Matrixdesk project",
        "FileDescription": "Matrixdesk - independent AnyDesk modification",
        "FileVersion": version,
        "InternalName": "Matrixdesk",
        "OriginalFilename": "Matrixdesk.exe",
        "ProductName": "Matrixdesk",
        "ProductVersion": version,
        "Comments": "Unofficial modification of AnyDesk 9.8.5; not affiliated with AnyDesk.",
    }
    entries = [block(key, (value + "\0").encode("utf-16le"), value_length=len(value) + 1)
               for key, value in strings.items()]
    string_info = block("StringFileInfo", children=[block("040904B0", children=entries)])
    var_info = block("VarFileInfo", children=[block("Translation", struct.pack("<HH", 0x409, 1200), 0, 4)])
    fixed = struct.pack("<13I", 0xFEEF04BD, 0x10000,
                        parts[0] << 16 | parts[1], parts[2] << 16,
                        parts[0] << 16 | parts[1], parts[2] << 16,
                        0x3F, 0, 0x40004, 1, 0, 0, 0)
    return block("VS_VERSION_INFO", fixed, 0, len(fixed), [string_info, var_info])


def update_branding(executable, icon_path, version):
    ico = icon_path.read_bytes()
    reserved, kind, count = struct.unpack_from("<HHH", ico)
    require(reserved == 0 and kind == 1 and count > 0, "Invalid Windows icon")
    group = bytearray(struct.pack("<HHH", 0, 1, count))
    resources = []
    for index in range(count):
        width, height, colors, reserved, planes, bits, size, offset = struct.unpack_from("<BBBBHHII", ico, 6 + index * 16)
        require(offset + size <= len(ico), "Truncated icon image")
        identifier = index + 1
        group += struct.pack("<BBBBHHIH", width, height, colors, reserved, planes, bits, size, identifier)
        resources.append((3, identifier, ico[offset:offset + size]))
    resources.extend([(14, 1000, bytes(group)), (14, 1001, bytes(group)),
                      (16, 1, version_resource(version))])
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.BeginUpdateResourceW.argtypes = [ctypes.c_wchar_p, ctypes.c_int]
    kernel.BeginUpdateResourceW.restype = ctypes.c_void_p
    kernel.UpdateResourceW.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
                                      ctypes.c_uint16, ctypes.c_void_p, ctypes.c_uint32]
    kernel.UpdateResourceW.restype = ctypes.c_int
    kernel.EndUpdateResourceW.argtypes = [ctypes.c_void_p, ctypes.c_int]
    kernel.EndUpdateResourceW.restype = ctypes.c_int
    handle = kernel.BeginUpdateResourceW(str(executable), False)
    if not handle:
        raise ctypes.WinError(ctypes.get_last_error())
    discard = True
    try:
        for resource_type, identifier, data in resources:
            buffer = ctypes.create_string_buffer(data)
            if not kernel.UpdateResourceW(handle, resource_type, identifier, 1033, buffer, len(data)):
                raise ctypes.WinError(ctypes.get_last_error())
        discard = False
    finally:
        if not kernel.EndUpdateResourceW(handle, discard) and not discard:
            raise ctypes.WinError(ctypes.get_last_error())
    return {"icon_sha256": hashlib.sha256(ico).hexdigest(), "icon_variants": count,
            "project_version": version}


def read_resource(pe, resource_type, identifier, language=1033):
    resource_rva, _ = pe.directory(2)
    root = pe.offset(resource_rva)
    directory = root
    for level, wanted in enumerate((resource_type, identifier, language)):
        named, numbered = struct.unpack_from("<HH", pe.data, directory + 12)
        match = None
        for index in range(named + numbered):
            name, destination = struct.unpack_from("<II", pe.data, directory + 16 + index * 8)
            if name == wanted:
                match = destination
                break
        require(match is not None, f"Missing resource {resource_type}/{identifier}/{language}")
        if level < 2:
            require(match & 0x80000000, "Expected resource subdirectory")
            directory = root + (match & 0x7FFFFFFF)
        else:
            require(not match & 0x80000000, "Expected resource data entry")
            rva, size = struct.unpack_from("<II", pe.data, root + match)
            offset = pe.offset(rva)
            return bytes(pe.data[offset:offset + size])


def build(input_path, output_directory):
    project = Path(__file__).resolve().parents[1]
    version = (project / "VERSION").read_text(encoding="utf-8").strip()
    original = input_path.read_bytes()
    require(hashlib.sha256(original).hexdigest() == SOURCE_SHA256,
            "Unsupported input. This builder requires the inspected AnyDesk 9.8.5 x86 executable.")
    require((output_directory / "MatrixUi.dll").is_file(), "Build MatrixUi.dll first using build.ps1")
    payload = decode_payload(original)
    pe = PortableExecutable(payload)
    patch_records = []
    for rva, expected_hex, replacement_hex, purpose in PATCHES:
        offset = pe.offset(rva)
        expected, replacement = bytes.fromhex(expected_hex), bytes.fromhex(replacement_hex)
        require(payload[offset:offset + len(expected)] == expected, f"Patch precondition failed at RVA {rva:x}")
        require(len(expected) == len(replacement), "Patch length mismatch")
        payload[offset:offset + len(replacement)] = replacement
        patch_records.append({"rva": hex(rva), "before": expected_hex, "after": replacement_hex, "purpose": purpose})
    extension = add_ui_extension(payload)
    filters = [{"id": lzma.FILTER_X86}, LZMA_FILTER | {
        "mode": lzma.MODE_NORMAL, "nice_len": 273, "mf": lzma.MF_BT4, "depth": 0}]
    print("Compressing and verifying Matrixdesk", flush=True)
    compressed = bytes.fromhex("5d00000004") + lzma.compress(bytes(payload), format=lzma.FORMAT_RAW, filters=filters)
    require(lzma.decompress(compressed[5:], format=lzma.FORMAT_RAW, filters=filters) == payload,
            "BCJ/LZMA roundtrip verification failed")
    require(len(compressed) <= 0x83AA00, "Compressed output exceeds the original data section capacity")
    output = bytearray(original)
    output[0x3400:0x3400 + len(compressed)] = transform(compressed)
    require(output[0x2800:0x2804] == struct.pack("<I", ORIGINAL_COMPRESSED_SIZE), "Unexpected decrypt length instruction")
    require(output[0x2AC9:0x2ACD] == struct.pack("<I", ORIGINAL_COMPRESSED_SIZE - 5), "Unexpected decoder length instruction")
    struct.pack_into("<I", output, 0x2800, len(compressed))
    struct.pack_into("<I", output, 0x2AC9, len(compressed) - 5)
    require(output[0x27B6:0x27BA] == struct.pack("<I", 0x800), "Unexpected DLL search policy instruction")
    struct.pack_into("<I", output, 0x27B6, 0xA00)
    size_references = []
    size_pattern = struct.pack("<I", ORIGINAL_PAYLOAD_SIZE)
    for offset in range(0x400, 0x2E00 - 3):
        if original[offset:offset + 4] == size_pattern:
            size_references.append(offset)
            struct.pack_into("<I", output, offset, len(payload))
    require(len(size_references) == 3, f"Unexpected loader payload-size references: {size_references}")
    outer = PortableExecutable(output)
    struct.pack_into("<II", output, outer.optional + 96 + 4 * 8, 0, 0)
    struct.pack_into("<I", output, outer.optional + 64, 0)
    output_directory.mkdir(parents=True, exist_ok=True)
    executable = output_directory / "Matrixdesk.exe"
    executable.write_bytes(output)
    branding = update_branding(executable, project / "assets" / "matrixdesk.ico", version)
    output = executable.read_bytes()
    require(output[0x3400:0x3400 + len(compressed)] == transform(compressed),
            "Resource update changed the packed payload")
    manifest = {"input_sha256": SOURCE_SHA256, "output_sha256": hashlib.sha256(output).hexdigest(),
                "payload_sha256": hashlib.sha256(payload).hexdigest(), "compressed_bytes": len(compressed),
                "extension": extension, "patches": patch_records, "branding": branding,
                "validation": {"expected_input": True, "patch_preconditions": True,
                               "compression_roundtrip": True, "runtime": "pending"},
                "signature": "Modified local executable; the original Authenticode directory is cleared."}
    (output_directory / "build-manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    (output_directory / "Matrixdesk.analysis.dll").write_bytes(payload)
    print(json.dumps({"executable": str(executable), "compressed_bytes": len(compressed), "sha256": manifest["output_sha256"]}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Build Matrixdesk from a locally supplied AnyDesk executable")
    parser.add_argument("--input", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    arguments = parser.parse_args()
    build(arguments.input.resolve(), arguments.output.resolve())

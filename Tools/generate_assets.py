#!/usr/bin/env python3
"""Generates the procedural test assets shipped with Vela.

The assets are deterministic so the repository can carry them as source and the
render tests can rely on stable imagery. Run from the repository root:

    python3 Tools/generate_assets.py
"""

from __future__ import annotations

import base64
import json
import math
import os
import struct
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "Assets")


def ensure(path: str) -> str:
    os.makedirs(path, exist_ok=True)
    return path


def write_png(path: str, width: int, height: int, pixels: bytes) -> None:
    """Writes an 8-bit RGB PNG using zlib only."""

    def chunk(tag: bytes, data: bytes) -> bytes:
        return (
            struct.pack(">I", len(data))
            + tag
            + data
            + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
        )

    stride = width * 3
    raw = bytearray()
    for y in range(height):
        raw.append(0)
        raw.extend(pixels[y * stride : (y + 1) * stride])

    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    payload = (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", header)
        + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
        + chunk(b"IEND", b"")
    )
    with open(path, "wb") as handle:
        handle.write(payload)


def checker_texture(size: int = 256, cell: int = 32) -> bytes:
    pixels = bytearray()
    for y in range(size):
        for x in range(size):
            is_light = ((x // cell) + (y // cell)) % 2 == 0
            base = 220 if is_light else 40
            pixels.extend((base, base, min(255, base + 10)))
    return bytes(pixels)


def normal_texture(size: int = 256) -> bytes:
    pixels = bytearray()
    for y in range(size):
        for x in range(size):
            u = x / size * 2.0 * math.pi * 4.0
            v = y / size * 2.0 * math.pi * 4.0
            nx = math.sin(u) * 0.25
            ny = math.cos(v) * 0.25
            nz = math.sqrt(max(0.0, 1.0 - nx * nx - ny * ny))
            pixels.extend(
                (
                    int((nx * 0.5 + 0.5) * 255),
                    int((ny * 0.5 + 0.5) * 255),
                    int((nz * 0.5 + 0.5) * 255),
                )
            )
    return bytes(pixels)


def roughness_texture(size: int = 256) -> bytes:
    pixels = bytearray()
    for y in range(size):
        for x in range(size):
            roughness = int(30 + (x / size) * 200)
            metallic = int((y / size) * 255)
            pixels.extend((0, roughness, metallic))
    return bytes(pixels)


def emissive_texture(size: int = 128) -> bytes:
    pixels = bytearray()
    for y in range(size):
        for x in range(size):
            glow = max(0, 255 - int(math.hypot(x - size / 2, y - size / 2) * 4))
            pixels.extend((glow, int(glow * 0.6), int(glow * 0.2)))
    return bytes(pixels)


def write_hdr_sky(path: str, width: int = 512, height: int = 256) -> None:
    """Equirectangular sky with a bright sun, stored as raw RGBE scanlines."""
    sun_direction = (0.4, 0.75, 0.5)
    length = math.sqrt(sum(component * component for component in sun_direction))
    sun = tuple(component / length for component in sun_direction)

    payload = bytearray()
    for y in range(height):
        v = (y + 0.5) / height
        theta = (0.5 - v) * math.pi
        for x in range(width):
            u = (x + 0.5) / width
            phi = (u - 0.5) * 2.0 * math.pi
            direction = (
                math.cos(theta) * math.sin(phi),
                math.sin(theta),
                math.cos(theta) * math.cos(phi),
            )
            horizon = max(0.0, direction[1])
            sky = (
                0.05 + 0.25 * horizon,
                0.12 + 0.45 * horizon,
                0.3 + 0.7 * horizon,
            )
            sun_amount = max(0.0, sum(a * b for a, b in zip(direction, sun)))
            sun_spot = 400.0 * (sun_amount ** 1500)
            color = (
                sky[0] + sun_spot * 1.0,
                sky[1] + sun_spot * 0.85,
                sky[2] + sun_spot * 0.6,
            )
            peak = max(color)
            if peak < 1e-32:
                payload.extend((0, 0, 0, 0))
            else:
                mantissa, exponent = math.frexp(peak)
                scale = mantissa * 256.0 / peak
                payload.extend(
                    (
                        min(255, int(color[0] * scale)),
                        min(255, int(color[1] * scale)),
                        min(255, int(color[2] * scale)),
                        exponent + 128,
                    )
                )

    header = f"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y {height} +X {width}\n".encode()
    with open(path, "wb") as handle:
        handle.write(header)
        handle.write(bytes(payload))


def write_wav(path: str, frequency: float, seconds: float, sample_rate: int = 44100) -> None:
    frames = int(seconds * sample_rate)
    samples = bytearray()
    for i in range(frames):
        t = i / sample_rate
        envelope = min(1.0, t * 20.0) * min(1.0, (seconds - t) * 20.0)
        value = int(math.sin(2.0 * math.pi * frequency * t) * envelope * 12000)
        samples.extend(struct.pack("<h", value))

    data_size = len(samples)
    with open(path, "wb") as handle:
        handle.write(b"RIFF")
        handle.write(struct.pack("<I", 36 + data_size))
        handle.write(b"WAVEfmt ")
        handle.write(struct.pack("<IHHIIHH", 16, 1, 1, sample_rate, sample_rate * 2, 2, 16))
        handle.write(b"data")
        handle.write(struct.pack("<I", data_size))
        handle.write(bytes(samples))


def gltf_document(vertices, indices, texture_uri: str, material: dict, name: str) -> dict:
    vertex_data = bytearray()
    for position, normal, uv in vertices:
        vertex_data.extend(struct.pack("<3f", *position))
        vertex_data.extend(struct.pack("<3f", *normal))
        vertex_data.extend(struct.pack("<2f", *uv))
    index_data = bytearray()
    for index in indices:
        index_data.extend(struct.pack("<I", index))

    binary = bytes(vertex_data) + bytes(index_data)
    encoded = base64.b64encode(binary).decode("ascii")

    vertex_stride = 8 * 4
    vertex_bytes = len(vertex_data)
    index_bytes = len(index_data)

    return {
        "asset": {"version": "2.0", "generator": "Vela Tools"},
        "scene": 0,
        "scenes": [{"name": name, "nodes": [0]}],
        "nodes": [{"name": name, "mesh": 0}],
        "meshes": [
            {
                "name": name,
                "primitives": [
                    {
                        "attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
                        "indices": 3,
                        "material": 0,
                        "mode": 4,
                    }
                ],
            }
        ],
        "materials": [material],
        "textures": [{"source": 0, "sampler": 0}],
        "images": [{"uri": texture_uri}],
        "samplers": [
            {"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497}
        ],
        "accessors": [
            {
                "bufferView": 0,
                "componentType": 5126,
                "count": len(vertices),
                "type": "VEC3",
                "min": [
                    min(v[0][0] for v in vertices),
                    min(v[0][1] for v in vertices),
                    min(v[0][2] for v in vertices),
                ],
                "max": [
                    max(v[0][0] for v in vertices),
                    max(v[0][1] for v in vertices),
                    max(v[0][2] for v in vertices),
                ],
            },
            {
                "bufferView": 1,
                "componentType": 5126,
                "count": len(vertices),
                "type": "VEC3",
            },
            {
                "bufferView": 2,
                "componentType": 5126,
                "count": len(vertices),
                "type": "VEC2",
            },
            {
                "bufferView": 3,
                "componentType": 5125,
                "count": len(indices),
                "type": "SCALAR",
            },
        ],
        "bufferViews": [
            {
                "buffer": 0,
                "byteOffset": 0,
                "byteLength": vertex_bytes,
                "byteStride": vertex_stride,
                "target": 34962,
            },
            {
                "buffer": 0,
                "byteOffset": 4 * 3,
                "byteLength": vertex_bytes - 4 * 3,
                "byteStride": vertex_stride,
                "target": 34962,
            },
            {
                "buffer": 0,
                "byteOffset": 4 * 6,
                "byteLength": vertex_bytes - 4 * 6,
                "byteStride": vertex_stride,
                "target": 34962,
            },
            {
                "buffer": 0,
                "byteOffset": vertex_bytes,
                "byteLength": index_bytes,
                "target": 34963,
            },
        ],
        "buffers": [
            {
                "byteLength": len(binary),
                "uri": "data:application/octet-stream;base64," + encoded,
            }
        ],
    }


def cube_mesh():
    faces = [
        ((0, 0, 1), (1, 0, 0), (0, 1, 0)),
        ((0, 0, -1), (-1, 0, 0), (0, 1, 0)),
        ((1, 0, 0), (0, 0, -1), (0, 1, 0)),
        ((-1, 0, 0), (0, 0, 1), (0, 1, 0)),
        ((0, 1, 0), (1, 0, 0), (0, 0, -1)),
        ((0, -1, 0), (1, 0, 0), (0, 0, 1)),
    ]

    vertices = []
    indices = []
    for normal, tangent, bitangent in faces:
        corners = [
            (-1, -1),
            (1, -1),
            (1, 1),
            (-1, 1),
        ]
        base = len(vertices)
        for corner in corners:
            position = tuple(
                normal[axis] * 1.0 + tangent[axis] * corner[0] + bitangent[axis] * corner[1]
                for axis in range(3)
            )
            uv = ((corner[0] + 1) * 0.5, (corner[1] + 1) * 0.5)
            vertices.append((position, normal, uv))
        indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])
    return vertices, indices


def sphere_mesh(segments: int = 32, rings: int = 16, radius: float = 1.0):
    vertices = []
    indices = []
    for ring in range(rings + 1):
        v = ring / rings
        theta = v * math.pi
        for segment in range(segments + 1):
            u = segment / segments
            phi = u * 2.0 * math.pi
            position = (
                radius * math.sin(theta) * math.sin(phi),
                radius * math.cos(theta),
                radius * math.sin(theta) * math.cos(phi),
            )
            normal = position
            vertices.append((position, normal, (u, v)))

    stride = segments + 1
    for ring in range(rings):
        for segment in range(segments):
            first = ring * stride + segment
            second = first + stride
            indices.extend([first, second, first + 1, first + 1, second, second + 1])
    return vertices, indices


def plane_mesh(size: float = 1.0, subdivisions: int = 4):
    vertices = []
    indices = []
    for y in range(subdivisions + 1):
        for x in range(subdivisions + 1):
            u = x / subdivisions
            v = y / subdivisions
            position = ((u - 0.5) * 2.0 * size, 0.0, (v - 0.5) * 2.0 * size)
            vertices.append((position, (0.0, 1.0, 0.0), (u, v)))

    stride = subdivisions + 1
    for y in range(subdivisions):
        for x in range(subdivisions):
            first = y * stride + x
            second = first + stride
            indices.extend([first, second, first + 1, first + 1, second, second + 1])
    return vertices, indices


def cylinder_mesh(segments: int = 32, radius: float = 0.5, height: float = 1.0):
    vertices = []
    indices = []
    half = height * 0.5
    for y_index, y in enumerate((-half, half)):
        for segment in range(segments + 1):
            u = segment / segments
            phi = u * 2.0 * math.pi
            position = (radius * math.sin(phi), y, radius * math.cos(phi))
            normal = (math.sin(phi), 0.0, math.cos(phi))
            vertices.append((position, normal, (u, float(y_index))))

    stride = segments + 1
    for segment in range(segments):
        first = segment
        second = first + stride
        indices.extend([first, second, first + 1, first + 1, second, second + 1])

    for y, normal in ((-half, (0.0, -1.0, 0.0)), (half, (0.0, 1.0, 0.0))):
        center = len(vertices)
        vertices.append(((0.0, y, 0.0), normal, (0.5, 0.5)))
        for segment in range(segments + 1):
            u = segment / segments
            phi = u * 2.0 * math.pi
            vertices.append(((radius * math.sin(phi), y, radius * math.cos(phi)), normal, (u, 0.0)))
        for segment in range(segments):
            if normal[1] > 0:
                indices.extend([center, center + 1 + segment, center + 2 + segment])
            else:
                indices.extend([center, center + 2 + segment, center + 1 + segment])
    return vertices, indices


def main() -> None:
    textures = ensure(os.path.join(ASSETS, "Textures"))
    models = ensure(os.path.join(ASSETS, "Models"))
    materials = ensure(os.path.join(ASSETS, "Materials"))
    hdri = ensure(os.path.join(ASSETS, "HDRI"))
    audio = ensure(os.path.join(ASSETS, "Audio"))
    scripts = ensure(os.path.join(ASSETS, "Scripts"))
    scenes = ensure(os.path.join(ASSETS, "Scenes"))
    prefabs = ensure(os.path.join(ASSETS, "Prefabs"))

    write_png(os.path.join(textures, "Checker.png"), 256, 256, checker_texture())
    write_png(os.path.join(textures, "CheckerNormal.png"), 256, 256, normal_texture())
    write_png(os.path.join(textures, "MetalRough.png"), 256, 256, roughness_texture())
    write_png(os.path.join(textures, "Emissive.png"), 128, 128, emissive_texture())
    write_hdr_sky(os.path.join(hdri, "Sky.hdr"))
    write_wav(os.path.join(audio, "Tone.wav"), 440.0, 1.0)
    write_wav(os.path.join(audio, "Chirp.wav"), 880.0, 0.5)

    material_red = {
        "name": "RedMetal",
        "pbrMetallicRoughness": {
            "baseColorFactor": [0.75, 0.12, 0.1, 1.0],
            "metallicFactor": 0.9,
            "roughnessFactor": 0.25,
        },
    }
    material_checker = {
        "name": "Checker",
        "pbrMetallicRoughness": {
            "baseColorFactor": [1.0, 1.0, 1.0, 1.0],
            "metallicFactor": 0.1,
            "roughnessFactor": 0.6,
            "baseColorTexture": {"index": 0},
        },
    }
    material_emissive = {
        "name": "Emissive",
        "pbrMetallicRoughness": {
            "baseColorFactor": [1.0, 0.6, 0.2, 1.0],
            "metallicFactor": 0.0,
            "roughnessFactor": 0.5,
        },
        "emissiveFactor": [1.0, 0.5, 0.1],
    }

    meshes = {
        "Cube": (cube_mesh(), "../Textures/Checker.png", material_checker),
        "Sphere": (sphere_mesh(), "../Textures/Checker.png", material_red),
        "Plane": (plane_mesh(), "../Textures/Checker.png", material_checker),
        "Cylinder": (cylinder_mesh(), "../Textures/Checker.png", material_emissive),
    }

    for name, (mesh, texture, material) in meshes.items():
        document = gltf_document(mesh[0], mesh[1], texture, material, name)
        with open(os.path.join(models, f"{name}.gltf"), "w", encoding="utf-8") as handle:
            json.dump(document, handle, indent=2)
            handle.write("\n")

    material_files = {
        "RedMetal.velamat": {
            "Name": "RedMetal",
            "Albedo": [0.75, 0.12, 0.1, 1.0],
            "Metallic": 0.9,
            "Roughness": 0.25,
        },
        "Checker.velamat": {
            "Name": "Checker",
            "Albedo": [1.0, 1.0, 1.0, 1.0],
            "Metallic": 0.1,
            "Roughness": 0.6,
            "AlbedoMap": "Textures/Checker.png",
            "NormalMap": "Textures/CheckerNormal.png",
            "MetallicRoughnessMap": "Textures/MetalRough.png",
        },
        "Gold.velamat": {
            "Name": "Gold",
            "Albedo": [1.0, 0.76, 0.33, 1.0],
            "Metallic": 1.0,
            "Roughness": 0.2,
            "Tiling": [2.0, 2.0],
        },
        "Emissive.velamat": {
            "Name": "Emissive",
            "Albedo": [1.0, 1.0, 1.0, 1.0],
            "Metallic": 0.0,
            "Roughness": 0.5,
            "Emissive": [1.0, 0.45, 0.1],
            "EmissiveMap": "Textures/Emissive.png",
        },
        "Glass.velamat": {
            "Name": "Glass",
            "Albedo": [0.6, 0.8, 0.9, 0.4],
            "Metallic": 0.0,
            "Roughness": 0.05,
            "Opacity": 0.4,
        },
    }

    for file_name, contents in material_files.items():
        with open(os.path.join(materials, file_name), "w", encoding="utf-8") as handle:
            json.dump(contents, handle, indent=2)
            handle.write("\n")

    for directory in (scenes, prefabs, scripts):
        keep = os.path.join(directory, ".gitkeep")
        if not os.path.exists(keep):
            with open(keep, "w", encoding="utf-8"):
                pass

    print("Generated test assets in", ASSETS)


if __name__ == "__main__":
    main()

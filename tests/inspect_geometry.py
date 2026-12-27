#!/usr/bin/env python3
"""Read a new reiserfsprogs image. Independent bounds and item packing checks."""
import struct
import sys

with open(sys.argv[1], "rb") as volume:
    def read(pos, n):
        volume.seek(pos)
        data = volume.read(n)
        assert len(data) == n
        return data

    sb = read(65536, 212)
    blocks, free, root, start, device, length = struct.unpack_from("<6I", sb)
    size, maximum, used, state = struct.unpack_from("<4H", sb, 44)
    assert root < blocks and free < blocks and device == 0 and state == 1
    assert start + length < blocks and size == 4096 and maximum >= used >= 2
    header = read((start + length)*size, 44)
    print("Geometry", struct.unpack_from("<11I4H", sb), struct.unpack_from("<I4H", sb, 64))
    print("Flags", sb[76:84].hex(), sb[116:140].hex(), sb[204:].hex())
    print("Header", struct.unpack_from("<11I", header))
    leaf = read(root*size, size)
    level, count, space = struct.unpack_from("<3H", leaf)
    assert level == 1 and count == 2
    end = size
    for i in range(count):
        entry = struct.unpack_from("<4I4H", leaf, 24 + 24*i)
        aux, n, at, version = entry[4:]
        assert at+n == end and at >= 24 + 24*count
        end = at
        print("Root item", entry, leaf[at:at+n].hex())
    assert end == space + 24 + count*24

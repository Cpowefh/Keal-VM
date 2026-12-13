#!/usr/bin/env python3
"""Inspect the actual guest DEX, including BUILD-visible method annotations.
Original small reader for the standard DEX structures; no reference-project code.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import zipfile

TARGET = 'Landroid/os/SystemClock;'
METHODS = ('uptimeMillis', 'elapsedRealtime', 'elapsedRealtimeNanos', 'currentThreadTimeMillis')
CRITICAL = 'Ldalvik/annotation/optimization/CriticalNative;'

class Dex:
    def __init__(self, data):
        if data[:4] != b'dex\n':
            raise ValueError('Not a standalone DEX')
        self.data = data
        self.string_count, self.string_off = self.u32(56), self.u32(60)
        self.type_count, self.type_off = self.u32(64), self.u32(68)
        self.proto_off, self.method_off = self.u32(76), self.u32(92)
        self.class_count, self.class_off = self.u32(96), self.u32(100)
        self.strings = {}
    def u32(self, off): return struct.unpack_from('<I', self.data, off)[0]
    def u16(self, off): return struct.unpack_from('<H', self.data, off)[0]
    def uleb(self, off):
        value = 0
        for shift in range(0, 35, 7):
            b = self.data[off]; off += 1; value |= (b & 127) << shift
            if not b & 128: return value, off
        raise ValueError('Invalid ULEB128')
    def string(self, index):
        if not 0 <= index < self.string_count: raise ValueError('Bad string index')
        if index not in self.strings:
            _, off = self.uleb(self.u32(self.string_off + 4 * index))
            self.strings[index] = self.data[off:self.data.index(b'\0', off)].decode('utf-8', errors='replace')
        return self.strings[index]
    def typ(self, index):
        if not 0 <= index < self.type_count: raise ValueError('Bad type index')
        return self.string(self.u32(self.type_off + 4 * index))
    def annotations(self, off):
        if not off: return []
        result = []
        for i in range(self.u32(off)):
            item = self.u32(off + 4 + i * 4)
            annotation_type, _ = self.uleb(item + 1)
            result.append(self.typ(annotation_type))
        return result
    def inspect(self):
        for i in range(self.class_count):
            off = self.class_off + 32 * i
            if self.typ(self.u32(off)) != TARGET: continue
            directory = self.u32(off + 20)
            annotation_map = {}
            if directory:
                fields, methods = self.u32(directory + 4), self.u32(directory + 8)
                records = directory + 16 + 8 * fields
                for j in range(methods):
                    index = self.u32(records + 8 * j)
                    annotation_map[index] = self.annotations(self.u32(records + 8 * j + 4))
            data = self.u32(off + 24)
            counts = []
            for _ in range(4):
                n, data = self.uleb(data); counts.append(n)
            for _ in range(counts[0] + counts[1]):
                _, data = self.uleb(data); _, data = self.uleb(data)
            result = []
            for count in counts[2:]:
                index = 0
                for _ in range(count):
                    diff, data = self.uleb(data); index += diff
                    flags, data = self.uleb(data); _, data = self.uleb(data)
                    if not flags & 0x100: continue
                    method = self.method_off + index * 8
                    name = self.string(self.u32(method + 4))
                    proto = self.proto_off + self.u16(method + 2) * 12
                    params = self.u32(proto + 8)
                    types = [] if not params else [self.typ(self.u16(params + 4 + 2 * k)) for k in range(self.u32(params))]
                    result.append({'name': name, 'descriptor': '(' + ''.join(types) + ')' + self.typ(self.u32(proto + 4)),
                                   'access_flags': flags, 'annotations': annotation_map.get(index, [])})
            return result
        return None

def inspect_jar(path):
    with zipfile.ZipFile(path) as jar:
        for name in jar.namelist():
            if name.startswith('classes') and name.endswith('.dex'):
                methods = Dex(jar.read(name)).inspect()
                if methods is not None:
                    return {'class': TARGET, 'dex_member': name, 'framework_sha256': hashlib.sha256(Path(path).read_bytes()).hexdigest(), 'native_methods': methods}
    raise ValueError('SystemClock is absent from actual guest framework.jar')

def main():
    a = argparse.ArgumentParser(); a.add_argument('jar', type=Path); a.add_argument('--output', type=Path)
    args = a.parse_args(); info = inspect_jar(args.jar)
    selected = {m['name']: m for m in info['native_methods'] if m['name'] in METHODS}
    if set(selected) != set(METHODS): raise ValueError('Required clock natives are missing')
    for name, method in selected.items():
        if method['descriptor'] != '()J' or method['access_flags'] & 0x109 != 0x109 or CRITICAL not in method['annotations']:
            raise ValueError('Unsupported guest clock ABI: ' + json.dumps(method))
    print(json.dumps(info, indent=2))
    if args.output:
        lines = ['# Generated from actual guest DEX; never assume an ABI from SDK number alone.',
                 'class.descriptor=' + TARGET, 'dex.member=' + info['dex_member'],
                 'framework.sha256=' + info['framework_sha256'], 'methods.count=4']
        for name in METHODS:
            lines += ['method.' + name + '.descriptor=()J', 'method.' + name + '.abi=CriticalNative']
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text('\n'.join(lines) + '\n')

if __name__ == '__main__': main()

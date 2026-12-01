"""Check CPU output and optionally compare all fields against a CUDA recording.
Uses only Python's standard library; does not render or alter the recordings.
"""
import argparse
from pathlib import Path
import struct
import math
import xml.etree.ElementTree as ET


def read(path):
    prefix, data = path.read_bytes().split(b'<AppendedData encoding="raw">_', 1)
    root = ET.fromstring(prefix + b'</VTKFile>')
    image = root.find('ImageData')
    extent = tuple(map(int, image.attrib['WholeExtent'].split()))
    n = math.prod(extent[i+1]-extent[i]+1 for i in (0, 2, 4))
    arrays = {}
    end = 0
    for a in image.findall('Piece/PointData/DataArray'):
        assert a.attrib['type'] == 'Float64'
        offset = int(a.attrib['offset'])
        assert offset == end
        count = n * int(a.attrib['NumberOfComponents'])
        size, = struct.unpack_from('<Q', data, offset)
        assert size == count*8
        values = struct.unpack_from(f'<{count}d', data, offset+8)
        assert all(map(math.isfinite, values))
        arrays[a.attrib['Name']] = values
        end = offset+8+size
    assert set(arrays) == {'density','velocity','liquid_fraction','liquid_mass','cell_type','solid'}
    assert data[end:] == b'\n</AppendedData></VTKFile>\n'
    assert all(0 <= v <= 1 for v in arrays['liquid_fraction'])
    assert all(v in (0,1,2,3) for v in arrays['cell_type'])
    assert all(v in (0,1,2,3) for v in arrays['solid'])
    return extent, arrays


def series(folder):
    return {int(float(e.attrib['timestep'])): folder/e.attrib['file']
            for e in ET.parse(folder/'flow.pvd').findall('Collection/DataSet')}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('recording', type=Path)
    parser.add_argument('--reference', type=Path)
    parser.add_argument('--atol', type=float, default=1e-10)
    args = parser.parse_args()
    frames = series(args.recording)
    assert frames and 0 in frames
    references = series(args.reference) if args.reference else None
    initial = None
    max_error = 0.
    compared = 0
    for step, path in sorted(frames.items()):
        geometry, fields = read(path)
        mass = math.fsum(fields['liquid_mass'])
        if initial is None:
            initial = mass
        assert initial > 0 and abs(mass-initial)/initial < 1e-9
        if references is not None and step in references:
            ref_geometry, ref = read(references[step])
            assert geometry == ref_geometry
            for name, values in fields.items():
                errors = [abs(a-b) for a,b in zip(values, ref[name])]
                error = max(errors, default=0.)
                assert error <= (0 if name in ('cell_type','solid') else args.atol), (step,name,error)
                max_error = max(max_error,error)
            compared += 1
    if references is not None:
        assert compared >= 2, 'Need at least two shared snapshots, including a noninitial state'
        print(f'PASS: {compared} matched snapshots, maximum absolute field error={max_error:.3g}')
    print(f'PASS: {len(frames)} complete six-field VTI snapshots through step {max(frames)}; conserved mass')

if __name__ == '__main__':
    main()

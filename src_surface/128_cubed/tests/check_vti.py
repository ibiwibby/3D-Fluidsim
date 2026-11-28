from pathlib import Path
import struct
import sys
import xml.etree.ElementTree as ET
p = Path(sys.argv[1])
header, payload = p.read_bytes().split(b'<AppendedData encoding="raw">_', 1)
root = ET.fromstring(header + b'</VTKFile>')
assert root.find('ImageData').attrib['WholeExtent'] == '0 11 0 11 0 11'
arrays = root.findall('ImageData/Piece/PointData/DataArray')
assert [a.attrib['Name'] for a in arrays] == ['density','velocity','liquid_fraction','liquid_mass','cell_type','solid']
offset = 0
for a in arrays:
    assert int(a.attrib['offset']) == offset
    n = 12**3 * int(a.attrib['NumberOfComponents'])
    length, = struct.unpack_from('<Q', payload, offset)
    assert length == n*8
    values = struct.unpack_from(f'<{n}d', payload, offset+8)
    name = a.attrib['Name']
    if name == 'velocity':
        assert values == tuple(v for x in range(12**3) for v in (x,2*x,-x))
    else:
        expected = {'density':1,'liquid_fraction':.5,'liquid_mass':.5,'cell_type':2,'solid':0}[name]
        assert all(v == expected for v in values)
    offset += length + 8
assert payload[offset:] == b'\n</AppendedData></VTKFile>\n'
series = ET.parse(p.with_suffix('.pvd')).getroot()
assert series.find('Collection/DataSet').attrib == {'timestep':'7','group':'','part':'0','file':'sample.vti'}
print('PASS: six VTI fields, binary offsets, vector ordering and PVD references')

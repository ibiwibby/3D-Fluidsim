"""Convert the project's uncompressed VTI/PVD output into an offline WebGL viewer."""
import argparse
import base64
import json
import re
import struct
import xml.etree.ElementTree as ET
import zlib
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
TYPES = {"Float64":"f8", "Float32":"f4", "UInt8":"u1", "Int32":"i4"}


def read_vti(path):
    data = path.read_bytes()
    marker = re.search(rb'<AppendedData\s+encoding=["\x27]raw["\x27]\s*>\s*_', data)
    payload = None
    if marker:
        payload = data[marker.end():]
        root = ET.fromstring(data[:marker.start()]+b"</VTKFile>")
    else:
        root = ET.fromstring(data)
    if root.attrib.get("type")!="ImageData" or root.attrib.get("compressor"):
        raise ValueError("Expected uncompressed VTK ImageData")
    image = root.find("ImageData")
    pieces = image.findall("Piece")
    if len(pieces)!=1 or pieces[0].attrib["Extent"]!=image.attrib["WholeExtent"]:
        raise ValueError("Expected one complete VTI piece")
    extent = list(map(int,image.attrib["WholeExtent"].split()))
    if len(extent)!=6:
        raise ValueError("Invalid grid extent")
    shape = tuple(extent[2*i+1]-extent[2*i]+1 for i in range(3))
    if min(shape)<2:
        raise ValueError("Expected a three-dimensional point grid")
    spacing = list(map(float,image.attrib.get("Spacing","1 1 1").split()))
    origin = list(map(float,image.attrib.get("Origin","0 0 0").split()))
    if len(spacing)!=3 or len(origin)!=3 or not np.isfinite(spacing+origin).all() or min(spacing)<=0:
        raise ValueError("Invalid grid coordinates")
    endian = "<" if root.attrib.get("byte_order","LittleEndian")=="LittleEndian" else ">"
    header = root.attrib.get("header_type","UInt32")
    if header not in ("UInt32","UInt64"):
        raise ValueError("Unsupported binary header type")
    header_format = endian+("Q" if header=="UInt64" else "I")
    header_bytes = struct.calcsize(header_format)
    fields = {}
    for array in pieces[0].findall("PointData/DataArray"):
        kind = array.attrib["type"]
        if kind not in TYPES:
            continue
        dtype = np.dtype(endian+TYPES[kind])
        components = int(array.attrib.get("NumberOfComponents",1))
        count = int(np.prod(shape))*components
        fmt = array.attrib.get("format","ascii")
        if fmt=="ascii":
            values = np.fromstring(array.text or "",sep=" ",dtype=dtype)
        elif fmt=="appended" and payload is not None:
            offset = int(array.attrib["offset"])
            if offset<0 or offset+header_bytes>len(payload):
                raise ValueError("Invalid appended array offset")
            size = struct.unpack_from(header_format,payload,offset)[0]
            if size!=count*dtype.itemsize or offset+header_bytes+size>len(payload):
                raise ValueError("Invalid appended array length")
            values = np.frombuffer(payload,dtype=dtype,count=count,offset=offset+header_bytes)
        else:
            raise ValueError("Supported arrays use ASCII or uncompressed raw appended data")
        if values.size!=count or not np.isfinite(values).all():
            raise ValueError("Invalid point array")
        fields[array.attrib["Name"]] = values.reshape(shape[2],shape[1],shape[0],components)
    if not fields:
        raise ValueError("No supported point fields")
    geometry = dict(shape=shape,spacing=spacing,origin=origin,extent=extent)
    return geometry,fields


def encode(array):
    values = np.asarray(array,dtype="<f4",order="C")
    if not np.isfinite(values).all():
        raise ValueError("Field overflows browser Float32 storage")
    return base64.b64encode(zlib.compress(values.tobytes(),6)).decode()


def read_series(source):
    if source.suffix.lower()==".pvd":
        root=ET.parse(source).getroot()
        if root.attrib.get("type")!="Collection":
            raise ValueError("Expected a PVD Collection")
        series=[(float(d.attrib["timestep"]),source.parent/d.attrib["file"])
                for d in root.findall("Collection/DataSet")]
    elif source.suffix.lower()==".vti":
        series=[(0.,source)]
    else:
        raise ValueError("Select a .pvd series or .vti snapshot")
    if not series or not np.isfinite([t for t,_ in series]).all() or any(a[0]>=b[0] for a,b in zip(series,series[1:])):
        raise ValueError("Expected strictly increasing finite timestamps")
    return series


def convert(source,destination,fill_field=None,playback_seconds=None,step_seconds=None,prefixes=(),release_gate=False):
    if playback_seconds is not None and (not np.isfinite(playback_seconds) or playback_seconds<=0):
        raise ValueError("Playback duration must be positive and finite")
    if step_seconds is not None and (not np.isfinite(step_seconds) or step_seconds<=0):
        raise ValueError("Physical timestep must be positive and finite")
    series=read_series(source)
    for prefix in reversed(prefixes):
        preceding=read_series(prefix)
        overlap=next((path for t,path in preceding if t==series[0][0]),None)
        if overlap is None or overlap.read_bytes()!=series[0][1].read_bytes():
            raise ValueError("Replay segments must share an identical restart snapshot")
        series=[entry for entry in preceding if entry[0]<series[0][0]]+series
    frames = []
    ever_wet=ever_dry=None
    solid_masks=[]
    previous_solid=None
    solid_index=None
    geometry = None
    ranges = {"density":[float("inf"),-float("inf")],"speed":[0.,0.]}
    diagnostic_presence = None
    solid_presence = None
    has_solids = False
    for time,path in series:
        grid,fields = read_vti(path)
        if geometry is None:
            geometry = grid
        if grid!=geometry:
            raise ValueError("Grid changes between snapshots")
        rho,vel = fields.get("density"),fields.get("velocity")
        diagnostic = rho is not None or vel is not None
        if diagnostic_presence is not None and diagnostic!=diagnostic_presence:
            raise ValueError("Diagnostic field availability changes between snapshots")
        diagnostic_presence = diagnostic
        if (diagnostic or not fill_field) and (rho is None or rho.shape[-1]!=1 or vel is None or vel.shape[-1]!=3):
            raise ValueError("Each frame requires point density and three-component velocity")
        solid = fields.get("solid")
        present = solid is not None
        if solid_presence is not None and present!=solid_presence:
            raise ValueError("Solid mask availability changes between snapshots")
        solid_presence = present
        if present and (solid.shape[-1]!=1 or not np.isin(solid,[0,1,2,3]).all()):
            raise ValueError("Expected solid codes 0=fluid, 1=wall, 2=obstacle, 3=metal pillar")
        frame = dict(time=time)
        if diagnostic:
            fluid = solid[...,0]==0 if present else np.ones(rho.shape[:3],dtype=bool)
            if fill_field:
                fluid &= rho[...,0]>0
            if not fluid.any():
                raise ValueError("Frame contains no fluid sites")
            ranges["density"][0] = min(ranges["density"][0],float(rho[...,0][fluid].min()))
            ranges["density"][1] = max(ranges["density"][1],float(rho[...,0][fluid].max()))
            ranges["speed"][1] = max(ranges["speed"][1],float(np.linalg.norm(vel[fluid],axis=-1).max()))
            frame.update(density=encode(rho),velocity=encode(vel))
        if present:
            if previous_solid is None or not np.array_equal(previous_solid,solid):
                encoded=encode(solid)
                if encoded not in solid_masks:
                    solid_masks.append(encoded)
                solid_index=solid_masks.index(encoded)
                previous_solid=solid.copy()
                has_solids |= bool((solid>0).any())
            frame["solidIndex"]=solid_index
        if fill_field:
            fraction = fields.get(fill_field)
            if fraction is None or fraction.shape[-1]!=1 or fraction.min()<0 or fraction.max()>1:
                raise ValueError("Liquid fraction must be a scalar point array in [0,1]")
            if step_seconds is not None and not diagnostic:
                # Match the viewer's existing byte mapping before compressing.
                fill=np.floor(fraction[...,0].astype(np.float64)*255+.5).astype(np.uint8)
                frame["fill"]=base64.b64encode(zlib.compress(fill.tobytes(),6)).decode()
                wet=fill>=128
                dry=~wet
                if ever_wet is None:
                    ever_wet,ever_dry=wet,dry
                else:
                    ever_wet|=wet
                    ever_dry|=dry
            else:
                frame["fill"] = encode(fraction)
        frames.append(frame)
    packet = dict(grid=geometry,frames=frames,ranges=ranges if diagnostic_presence else {},surfaceOnly=not diagnostic_presence,fillField=fill_field,source=source.name,hasSolids=has_solids)
    if playback_seconds is not None:
        packet["playbackSeconds"]=playback_seconds
    if solid_masks:
        packet["solidMasks"]=solid_masks
    if step_seconds is not None:
        packet["stepSeconds"]=step_seconds
        if not diagnostic_presence and fill_field:
            packet["fillBytes"]=True
            # A cube can meet the surface only if it has a potentially wet
            # corner and a potentially dry corner. This remains true during
            # linear interpolation and the viewer's one-cell pinhole filter.
            nz,ny,nx=ever_wet.shape
            cube_shape=(nz-1,ny-1,nx-1)
            wet_cubes=np.zeros(cube_shape,dtype=bool)
            dry_cubes=np.zeros(cube_shape,dtype=bool)
            for z in range(2):
                for y in range(2):
                    for x in range(2):
                        corners=np.s_[z:z+nz-1,y:y+ny-1,x:x+nx-1]
                        wet_cubes|=ever_wet[corners]
                        dry_cubes|=ever_dry[corners]
            z,y,x=np.nonzero(wet_cubes&dry_cubes)
            cubes=(x+nx*(y+ny*z)).astype("<i4")
            deltas=np.diff(cubes,prepend=np.int32(0)).astype("<i4",copy=False)
            packet["surfaceCubeDeltas"]=base64.b64encode(zlib.compress(deltas.tobytes(),6)).decode()
        duration=(frames[-1]["time"]-frames[0]["time"])*step_seconds
        if playback_seconds is None and duration:
            packet["playbackSeconds"]=duration
    metadata=source.parent/"run.txt"
    settings={}
    if metadata.exists():
        settings=dict(line.split("=",1) for line in metadata.read_text().splitlines() if "=" in line)
        closed=settings.get("closed_ends")=="1"
        if settings.get("channel")=="1":
            packet["label"]="Closed box" if closed else "Periodic channel"
            packet["closedEnds"]=closed
        elif fill_field and settings.get("scene") in ("dam","waterfall","collision","slide","spiral"):
            scene=settings["scene"]
            packet["scene"]=scene
            packet["waterfall"]=scene in ("waterfall","slide","spiral")
            if packet["waterfall"]:
                drop=int(settings.get("ledge_drop",0))
                packet["label"]="Waterfall · Sloped ledge" if drop else "Waterfall"
                if settings.get("obstacle")=="square_pillar":
                    packet["pillar"]=True
                    if int(settings.get("pillar_gap",0))>0:
                        packet["pillarX"]=int(settings["pillar_x"])
                    packet["label"]="Waterfall · Steel pillar"
                if drop and settings.get("ramp_boundary")=="interpolated":
                    packet["ramp"]=dict(height=int(settings["ledge_height"]),
                                        end=int(settings["ledge_length"]),drop=drop,
                                        anchor=int(settings.get("reservoir_end",geometry["shape"][0]//3)))
                if scene=="slide":
                    packet["label"]="Water slide · Drain and catch basin"
                    packet["drainDeck"]=True
                if scene=="spiral":
                    packet["label"]="Spiral flume · Two turns"
            else:
                packet["label"]=("Offset dam breaks" if int(settings.get("collision_offset",0)) else "Head-on dam breaks") if scene=="collision" else "Dam break"
            packet["damBreak"]=True
        if "steps" in settings:
            requested=int(settings["steps"])
            packet["requestedSteps"]=requested
            packet["partial"]=frames[-1]["time"]<requested
    if release_gate:
        scene=settings.get("scene")
        if not fill_field or scene not in ("dam","collision") or frames[0]["time"]!=0:
            raise ValueError("Release gates require a dam or collision replay starting at step zero")
        nx,ny,_=geometry["shape"]
        gap=int(settings["side_gap"])
        height=int(settings["fill_height"])
        offset=int(settings.get("collision_offset",0))
        front=nx//3+.5
        center=(ny-1)/2
        locations=[[front,center-offset]]
        if scene=="collision":
            locations.append([nx-1-front,center+offset])
        packet["releaseGate"]=dict(locations=locations,height=height,width=ny-2-2*gap)
    template = (ROOT/"src/vtk_view.html").read_text(encoding="utf8")
    if settings.get("backend")=="serial_cpu" and settings.get("scene")=="dam":
        title = "Dam Break (CPU)"
        packet["label"] = title
        template = template.replace("<title>D3Q19 field viewer</title>", f"<title>{title}</title>")
        template = template.replace("<h1>D3Q19 field viewer</h1>", f"<h1>{title}</h1>")
    library = (ROOT/"vendor/three.min.js").read_text(encoding="utf8")
    surface = (ROOT/"src/volume_replay.js").read_text(encoding="utf-8-sig")
    tracers = (ROOT/"src/vtk_tracers.js").read_text(encoding="utf8")
    html = template.replace("/* THREE */",library).replace("/* SURFACE */",surface).replace("/* TRACERS */",tracers)
    html = html.replace("/* DATA */",json.dumps(packet,separators=(",",":")).replace("</","<\\/"))
    destination.parent.mkdir(parents=True,exist_ok=True)
    destination.write_text(html,encoding="utf8")
    print(f"Imported {len(frames)} frames, grid {geometry['shape']}, times {frames[0]['time']}..{frames[-1]['time']}")
    print(f"{destination}: {destination.stat().st_size:,} bytes")


if __name__=="__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("source",type=Path)
    p.add_argument("destination",type=Path)
    p.add_argument("--fill-field",help="Optional liquid fraction point array in [0,1]")
    p.add_argument("--playback-seconds",type=float,help="Duration of one pass at 1× speed")
    p.add_argument("--step-seconds",type=float,help="Physical seconds per solver step")
    p.add_argument("--prefix-pvd",type=Path,action="append",default=[],help="Earlier replay segment, ordered by time")
    p.add_argument("--release-gate",action="store_true",help="Add a visual gate lift before a dam break starts")
    args = p.parse_args()
    convert(args.source,args.destination,args.fill_field,args.playback_seconds,args.step_seconds,args.prefix_pvd,args.release_gate)

"""Render a mid-plane section of the saved waterfall VTI arrays."""
import argparse
from pathlib import Path
import xml.etree.ElementTree as ET
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.colors import ListedColormap

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("recording", type=Path)
args = parser.parse_args()
fig, axes = plt.subplots(1, 3, figsize=(8,2.05), sharey=True)
for ax, step in zip(axes,[0,10400,24000]):
    path = args.recording / f"surface_{step:06d}.vti"
    head, raw = path.read_bytes().split(b'<AppendedData encoding="raw">_',1)
    xml = ET.fromstring(head+b"</VTKFile>")
    fields = {}
    for a in xml.findall(".//PointData/DataArray"):
        dtype = {"UInt8":"u1","Float32":"<f4"}[a.attrib["type"]]
        fields[a.attrib["Name"]] = np.frombuffer(raw,dtype,256*128*128,int(a.attrib["offset"])+8).reshape(128,128,256)[:,64,:]
    ax.imshow(fields["liquid_fraction"],origin="lower",cmap=ListedColormap(["#fafafa","#87bfd2","#207090"]),vmin=0,vmax=1)
    ax.imshow(np.ma.masked_equal(fields["solid"],0),origin="lower",cmap=ListedColormap(["#50555a"]))
    ax.set_title(f"Step {step:,}", fontsize=10)
    ax.set(xlabel="x (sites)",xticks=[0,100,200],yticks=[0,60,120])
axes[0].set_ylabel("z (sites)")
fig.tight_layout(pad=.25)
fig.savefig(root/"figures"/"waterfall-section.pdf",bbox_inches="tight")

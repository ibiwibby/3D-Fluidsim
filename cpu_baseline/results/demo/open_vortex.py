"""Launch ParaView with a ready-to-play glyph view of the CPU vortex."""
from paraview.simple import *

paraview.simple._DisableFirstRenderCameraReset = False
data = OpenDataFile(r"C:/Users/Ibrah/Desktop/ECE_379K/3D-Fluidsim/cpu_baseline/results/demo/flow.vtk.series")
data.UpdatePipeline(time=0)
view = GetActiveViewOrCreate("RenderView")
glyph = Glyph(Input=data, GlyphType="Arrow")
glyph.OrientationArray = ["POINTS", "velocity"]
glyph.ScaleArray = ["POINTS", "No scale array"]
glyph.ScaleFactor = 9.0
glyph.GlyphMode = "Uniform Spatial Distribution (Bounds Based)"
glyph.MaximumNumberOfSamplePoints = 1600
glyph.Seed = 11
glyph.UpdatePipeline(time=0)
print("source points:", data.GetDataInformation().GetNumberOfPoints())
print("glyph points:", glyph.GetDataInformation().GetNumberOfPoints())
print("timesteps:", data.TimestepValues)
display = Show(glyph, view)
display.Representation = "Surface"
ColorBy(display, ("POINTS", "velocity", "Magnitude"))
display.RescaleTransferFunctionToDataRange(True, False)
display.SetScalarBarVisibility(view, True)
Hide(data, view)
view.ViewSize = [1400, 900]
view.ResetCamera()
SetActiveSource(glyph)
Render()
print("Ready: 1600 velocity arrows, magnitude coloring, timesteps", data.TimestepValues)

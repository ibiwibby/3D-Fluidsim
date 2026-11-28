# From a filled D3Q19 domain to a moving water surface

The previous solver treated every non-solid location as fluid. A density disturbance or a driving force changed the fluid's pressure and velocity, but there was no water–air boundary: the whole available space was already filled.

This solver introduces a separate question at every location: **how much of this cell contains water?** It keeps the D3Q19 description of liquid motion and adds a moving boundary between water and an unmodeled atmosphere.

## Density and amount of water are different

Density describes the liquid itself. Liquid fraction describes how much space that liquid occupies. A full cell and a half-filled cell can both contain water with density near one. Their water masses differ because their filling fractions differ.

The simulation now distinguishes liquid, partially filled interface, gas, and solid cells. Interface cells carry a conserved water mass as well as the distributions used to calculate density and velocity. A cell becomes liquid when it fills and becomes gas when it empties.

## Air supplies pressure, rather than acting as a wall

The new model evolves water only. Air is represented by a fixed atmospheric pressure at the water surface; it is not another fluid with its own velocity and density evolution. Missing contributions arriving from the air side are reconstructed to impose that pressure. Solid tank walls still reflect flow using the existing bounce-back idea.

This approximation supports free-surface motion without paying for a full two-fluid simulation. It cannot predict wind, air drag, or pressure buildup in trapped air pockets. Surface tension and wetting/contact-angle physics are not included in this first version.

## The surface follows water mass

Water exchanged between neighboring cells changes how full each surface cell is. As cells fill or empty, the interface is rebuilt around them. Newly wetted locations receive initial fluid information from surrounding liquid.

A cell cannot simply discard water when it becomes full, or erase a deficit when it empties. Conversion therefore redistributes excess or deficient mass to neighboring interface cells. If there is nowhere eligible to send it, conversion is postponed and the mass is retained. Small temporary overfill or underfill is tracked rather than silently deleted. Large excursions stop the simulation.

Liquid fraction is bounded to zero through one for visualization; that display operation does not change the stored mass. Diagnostics report the unbounded interface filling ratios so visualization cannot hide an interface failure.

## The scene is a tank, not a continuously driven channel

The previous obstacle scene used a force along the channel to sustain flow in a completely filled domain. The new default is a block of water initially occupying one side of a closed tank, with gas in the remaining space. Gravity acts downward, causing a dam-break-like spreading motion. There is no central sphere in this initial scene.

A second scene starts with a flat, stationary half-filled tank and no gravity. It is a verification case: the surface should stay still. Gravity may be enabled explicitly for that tank, but the uniform initial liquid density is not an exact hydrostatic initialization, so a settling transient is expected.

All six outer planes are solid. The gas inside still represents prescribed atmospheric pressure, so the model does not behave as a sealed compressible-air vessel. The top wall exists as a numerical boundary if water reaches it.

## A water mesh can now be extracted

The output still includes density and velocity, but also exports liquid fraction, water mass, cell type, and the solid mask. The half-filled boundary (liquid fraction 0.5) can be extracted as a contour in ParaView to produce a visible water surface.

The simulation determines where that surface moves. Shading, reflections, and refraction remain rendering choices. The default grid is now 128-by-128-by-128, refined from the original 32³ checkpoint. This improves geometric resolution but does not add spray, surface tension, or a dedicated droplet model. Contouring near walls also creates the boundary of the occupied water volume; it is not a specialized water–air-only mesher.

## What stays the same

The liquid still uses D3Q19 populations, fixed lattice weights, relaxation toward equilibrium, and streaming to neighboring cells. Gravity uses the same family of force integration as the channel solver, generalized to the downward direction. GPU updates remain parallel, with distinct stages separating neighbor-dependent decisions.

The original `src_3D` solver is preserved. This 128³ implementation lives independently in `src_surface/128_cubed`; the original 32³ version remains in `src_surface`.

## What has been demonstrated, and what remains

Local host tests exercise the same update rules used by the GPU kernels. They check a stationary interface, conservation during gravity-driven motion and cell conversion, lattice/force identities, and the binary visualization format. These are implementation checks, not a validated hydrodynamic benchmark.

CUDA compilation, device execution, and Compute Sanitizer checks still need to run on an NVIDIA GPU. Quantitative dam-break/hydrostatic reference comparisons and resolution studies are also still needed. The current scheme uses missing-population pressure reconstruction and simple equilibrium refilling; it is an initial free-surface implementation, not a claim that all challenging interface configurations are robust. Larger forces, longer runs, and thin sheets require further validation.

## Method references

- Thürey et al., [Interactive Free Surface Fluids with the Lattice Boltzmann Method](https://www10.cs.fau.de/publications/reports/TechRep_2005-04.pdf): mass tracking, interface classification, and conservative redistribution.
- Schwarzmeier and Rüde, [Analysis and comparison of boundary condition variants in the free-surface lattice Boltzmann method](https://arxiv.org/abs/2207.13962): pressure reconstruction choices and their limitations.
- Schwarzmeier and Rüde, [Comparison of refilling schemes in the free-surface lattice Boltzmann method](https://arxiv.org/abs/2207.14496): initialization of newly activated fluid locations.
- Guo, Zheng, and Shi, [Discrete lattice effects on the forcing term in the lattice Boltzmann method](https://doi.org/10.1103/PhysRevE.65.046308): body-force integration.

## Refinement to 128³

The tank and water block now use four times as many grid locations along each
axis. The block still fills roughly one-third of the tank length and half its
height. Walls and the liquid–air interface remain thin numerical layers. The
physical features are the same: gravity-driven spreading, mass-conserving surface
tracking, and prescribed atmospheric pressure.

Finer resolution also changes the time and force scales. We keep the relaxation
time (and lattice viscosity) unchanged, reduce lattice gravity by 64, and run
16 times as many timesteps to represent approximately the same duration. The
new default is 16,000 steps with snapshots every 1,600 steps, yielding
11 animation frames including the initial state. Fewer saved frames reduce storage without changing the simulated duration. This is intended to refine the same flow rather than
turn it into a much stronger or differently viscous dam break. Discrete wall
positions and rounded block dimensions make this an approximate similarity.

Results now go to `results/surface128/`. The larger fields require roughly
1.4 GiB for the complete output series. The existing small-grid tests are retained;
checks of the 128³ setup do not establish the correctness or stability of the
full large-grid evolution. GPU validation and a comparison between resolutions
are still required.

# nuRCADE coastal demo · Design and production plan

**Working title — The Last Clearance**

Visual baseline at `ff35804` on 18 December 2026. The prototype records the first completed step. The remaining stages are proposals. Keep the current demo playable at each step.

## Armory prototype · First pass

[OpenGL comparison, original on the left](coastal-review/armory-route.jpg). Each row uses the same panoramic camera before and after the change. The 960 × 540 source frames omit the HUD. From top to bottom the camera positions (x, y, facing in degrees) are (2.5, 14.45, 270), (8.5, 1.5, 0), (11.5, 5.5, 320) and (12.5, 1.5, 0). The lift is open. The third view shows the side passage.

The coastal generator adds ten straight sections, three corners, one T and two ends in the northern wing. Trial thickness is 0.10 cell. Each piece uses editable v3 wall spans. The route retains the green lock and the courtyard detour. The editor brushes below remain future work.

The eight original AI-generated armory textures are color maps. Four were replaced by the scans described below. Worn returns and ochre junctions mark traffic, blue panels distinguish the service passage, and a single olive panel with a white cross marks the pickup. The epoxy uses tile footsteps. The lighting pass adds three ceiling fixtures. No global shader changes were made.

## Armory prototype · Surface detail

[OpenGL material comparison](coastal-review/armory-pbr.jpg) against `9eede46`, with the same ceiling lights and 960 × 540 cameras. From top to bottom the positions (x, y, facing in degrees) are (3.3, 9.5, 228), (11.86, 1.48, 119) and (13.48, 1.75, 344).

Version 3 textures may specify `"wallMaterial": {"roughness": 0.48, "relief": 0.65, "panels": 4}`. Roughness ranges from 0.07 to 1, relief strength from 0 to 2, and the number of vertical panels from 0 to 32. Zero panels disables the regular seams. Edit them in the editor under **Library → Material**; v2 export strips them. Change the coastal presets in `tests/New-DemoEnvironmentProps.ps1`.

OpenGL builds one mipmapped detail texture at first upload per configured finish. RG stores the tangent normal XY, B the cavity factor and A roughness. The reference relief comes from panel spacing and local color contrast. Painted graphics can therefore pick up shallow relief. Treat this as an approximation until measured material maps are available. Painted steel behaves as a dielectric. No panorama reflection is applied to interior panels. Floor, ceiling, cutouts, animated overlays and unconfigured surfaces keep their previous shading.

## Armory prototype · Scanned materials and display resolution

[OpenGL comparison, `e264b99` at the former 1080-line cap on the left](coastal-review/armory-rustic.jpg). Both columns show the player's 2880 × 1800 output. From top to bottom the positions (x, y, facing in degrees) are (8.5, 1.5, 0), (10.5, 7.5, 0), (13.48, 1.75, 344) and (3.3, 9.5, 228).

**Direction.** The Armory should look old and used, not clinical. The white ceiling grid and clean plaster are gone. Brick forms the shell, worn blue panels mark the service spine, rusted plates line the side passage, flaking rusted steel frames the windows corrugated iron covers the ceiling and worn tiles the floor. Blue and ochre panels, lockers and the medical cross keep their role as landmarks. The three fixtures are warmer and reach further.

Version 3 textures may specify `"surfaceMaterial": {"normalTexture": "ca", "armTexture": "cb", "repeat": 2}`. The texture itself is the base color. The normal map uses the OpenGL orientation. The ARM map packs occlusion, roughness and metallic in RGB. All three need distinct, opaque, mapped textures and load at their native size. `repeat` (1 to 8, default 1) tiles the images inside a cell to keep bricks at a natural scale. A texture cannot also have `wallMaterial`. Edit them in the editor under **Library → Material**; v2 export strips them. The classic renderer draws the base color once per cell. Sources, authors and licenses are listed in the [asset credits](../tests/fixtures/environment-props/README.md).

OpenGL now draws at display resolution with 4× multisampling. Opaque surfaces use trilinear filtering with up to 8× anisotropy. Sprites, cutouts and color-keyed textures keep exact texels. Ambient light gives normal maps some relief away from lamps. **View → Quality → Fast** restores the 1080-line cap without multisampling. On a Radeon 8060S the render call, including readback, takes about 4 ms median at 2880 × 1800. This is a spot measurement of 20 frames per camera without presentation, not the 60-second test below.

## Decision

Start with the walk from the **Armory lift to the green key**. It is the first indoor impression, the least consistent mix of finishes on the main route and a good test of thin partitions, medical glass, enemy sight lines and the guide. Make this short walk convincing before reworking eight more floors. Preserve fast movement, readable sprite silhouettes, the white guide and the view of the sea.

## What the current build shows

I sampled the generated `coastal.world.json` in the OpenGL player from two positions on each of nine floors, looking at 0°, 90°, 180° and 270°. The sheets show 640 × 360 panoramic frames reduced to half size, with no HUD. The first position is the layer start or the shuttle after landing. Some starts face a wall or a closed lift. The second is an interior or roof viewpoint. These are spot checks of composition and material use. Inspect full-size moving frames separately for aliasing, frame time and texture sharpness.

| Floors in row order | First position | Second position | Second camera positions in cells (x, y) |
| --- | --- | --- | --- |
| Roof, Armory, Laboratory | [Starts](coastal-review/audit0.jpg) | [Rooms](coastal-review/rooms0.jpg) | (12.5, 7.25), (3.5, 10.5), (11.5, 10.5) |
| Library, Industrial, Legal | [Starts](coastal-review/audit1.jpg) | [Rooms](coastal-review/rooms1.jpg) | (7.5, 10.5), (7.5, 3.5), (6.5, 4.5) |
| Archives, Service, Vault | [Starts](coastal-review/audit2.jpg) | [Rooms](coastal-review/rooms2.jpg) | (5.5, 11.5), (4.5, 5.5), (9.5, 3.5) |

![OpenGL baseline of roof, Armory and Laboratory](coastal-review/rooms0.jpg)

### Material and space audit

Angles below identify the sheet columns. Texture keys refer to the generated snapshot and can change on regeneration.

| Location | Keep | Problem and proposed correction |
| --- | --- | --- |
| Coastal Rooftop, room 180° and start 90° | The ramp markings frame the ship. Glass keeps the skyline legible. | The shuttle lining looks soft beside the ramp. Check UV scale on the inner shell. Separate floor traction strips, painted ribs and warm door indicators. Use low shielded deck fixtures near the landing pad. |
| Armory & Infirmary, start 0° and room 0° | The concrete window wall, supply crates and metal lift give useful scale. | Classical marble and red inlays (11), patterned floors, masonry overhead, luminous cyan panels and control racks compete. Replace the decorative corridor first. Give storage and triage distinct floors and a continuous ceiling grid. Limit controls to usable stations. |
| Laboratory, room 0° and 270° | The lit bench and ramp make a good destination. | Dark green wall panels (9f) and diamond plate (95) cover large areas. The microscope blends into the back wall. Use washable warm white panels at benches, dark kick plates and light under shelves. Keep grating beside machinery. |
| Library, start 90° and 180° | Timber and book spines make the floor immediately identifiable. | Shelves wrap a solid corner like printed wallpaper. Give shelf ends a solid side, inset the books and break long runs with reading lights. Keep the mass of real stacks. |
| Industrial Complex, room 270° | The grated walkway and heavy doors suggest machinery. | Burgundy gallery wallpaper (16) with gold trim, lava brick (24) and ornamental columns contradict the machinery. Use steel uprights, plain blockwork and guarded pipes with maintenance markings. |
| Legal Office, room 0° and 90° | Chairs already suggest a meeting space. | Gothic panels (88) and dark wood (82) duplicate the Library. Chairs float visually in a large hall. Enclose a meeting room in acoustic glass, group furniture around a table and move hazard drums to storage. |
| Forbidden Archives, room 180° and 270° | The control corner and exterior light create contrast. | A few isolated shelves and domestic furniture sit on an industrial floor. Build compact numbered storage aisles, a scanning desk and a locked evidence case. |
| Service Deck, room 270° | The compressor provides an obvious purpose. | Green walls and dark grating read as another Laboratory. Connect machinery with pipes, use bare concrete and mark a continuous maintenance path. Light gauges locally. |
| Blue Vault, room 90° and 180° | The glowing enemy is a strong focal point. | Dirty grey masonry (c7/c6) and a generic tiled ceiling give the objective no visual hierarchy. Introduce a recessed blast door, radial bolts, a blue seal and grazing light on the approach. Reserve the strongest blue for the destination. |

### Why quality varies

- **Scale.** Each floor uses a 16 × 16 grid. The normal wall is 512 units high and a cell is 512 units wide. A full cell of masonry is consequently as thick as a storey is tall. Of 116 Armory cells containing wall spans without an enabled door, only 29 use any footprint. Laboratory has 50 of 96 and Library 46 of 94. This count includes windows, stacks and lift surrounds. Inspect function before thinning.
- **Surface response.** In [OpenGLRenderer.cpp](../src/win/OpenGLRenderer.cpp), meshes can supply metallic, roughness, normal and emissive data via `applyModelMaterial`. Ordinary wall surfaces usually take the simpler color and light path. A glossy model next to a wall with highlights painted into the image can suggest two different light sources. Verify with a moving lamp and fixed exposure.
- **Image detail.** [SetupWorld](../src/app/nuRCADE.cpp) normally requests 512 × 512 for panel textures. Models, panoramic sky and sky mask have exceptions. Many source walls already measure 512 × 512. A larger source needs a matching loading policy. Nearest sampling makes high-frequency grates and ceiling grids priority candidates for a motion test.
- **Presentation.** Fullscreen OpenGL currently fits the scene within 2560 × 1080 while the HUD stays at client resolution. A 16:9 1440p or 4K monitor gets a 1920 × 1080 scene. At native 1080p raising the cap alone changes nothing. The renderer reads pixels back before presentation, so profile this transfer separately.

## Proposed story

The coastal tower controls an evacuation channel. A containment alarm sealed the building and an automated broadcast is directing rescue ships into a closed harbour. The player lands with a white maintenance robot to stop the broadcast. The building still recognizes the robot as service equipment, explaining why guards mostly ignore it. Its maintenance privileges can locate doors, but a human must authorize the override.

**Opening line** — “Those ships are following a false signal. Take the pistol. I know a way to the transmitter.”

| Existing stop | What the player does | What the environment reveals |
| --- | --- | --- |
| Roof → Armory | Follow the robot to the lift and collect the green medical pass in triage. | An evacuation stretcher points toward an empty lift. A monitor shows the last patient transfer. |
| Laboratory | Use green access to recover the red quarantine credential. | A disconnected sensor is still reporting an active breach. The alarm was falsified. |
| Library | Follow red clearance into the records stacks and recover the blue authorization. | A paper evacuation chart shows the safe channel. The robot recognizes the broadcast as a recording. |
| Blue Vault | Use blue clearance at the existing goal. | Proposed ending — the transmission stops, a harbour beacon turns white and the guide says “They've changed course.” |

Keep the current pistol → green → red → blue → goal order in `guideTarget`. First tell the story with existing monitors, signs, objects and short, one-time guide lines. The ending and any interactive terminals are later work. Retain the current win trigger until an end sequence is tested. No extra mandatory fetch quests.

Industrial can reveal the backup transmitter, Legal the evacuation order, Archives the overwritten log and Service the maintenance bypass. Each optional floor should offer a useful supply cache and one clue. Keep all lift destinations accessible under the current rules. Display names may evolve while layer IDs, access checks and save references remain stable.

## Build order

### 1 · One playable corridor

- [ ] Freeze a repeatable comparison walk from the lift at (2.5, 14.5) through the Armory to green access. Include the courtyard, a corner viewed diagonally and the infirmary window. Record camera pose, sun angle, door state and a short combat pass. Measure current travel time, frame times and memory.
- [ ] Sketch storage, triage and the dividing wall in the editor. Give the player one clear landmark on exiting the lift, a lit medical cross visible beyond storage. A matching symbol and text on the pass avoid relying on color alone.
- [ ] Build one straight, one corner and one junction using existing spans. Hold lighting and camera constant. Compare with the current layout before replacing finishes. Then try painted steel lockers, sealed concrete, pale medical vinyl and frosted lower glazing. Align ceiling lights with actual illuminated areas.
- [ ] Keep the lift clear, check a monster encounter in both directions and return with the guide. Ask a fresh player to identify the room and the next destination with guidance muted. Review screenshots and gameplay before expanding.

### 2 · Turn the successful shapes into editor tools

Use [WallSpan footprints](../src/engine/WorldMeshBuilder.cpp) and the existing [facade join](../tests/Add-DemoFloorPlan.ps1) as the prototype. The editor already exposes numeric bounds. Add straight **I**, corner **L** and junction **T** brushes with ghost preview, quarter turns, thickness, inside/outside finish, undo and multi-cell painting. Offer automatic joins with manual override. Keep presets editable after reopening.

| Brush | Occupied area inside a unit cell |
| --- | --- |
| I east–west | Horizontal band across the full width |
| L east–south | Horizontal band from the west edge of the center square to the east edge, plus the south arm starting at the bottom of the square |
| T west–east–south | Full horizontal band plus the same south arm |

For thickness *t*, center edges are *(1−t)/2* and *(1+t)/2*. Rotate the rectangles, face flags and directional textures together. Share the center square once. Split long faces at joins so only the contact patch disappears. Preserve visible end caps and continuous UV scale around reveals. Avoid overlapping surfaces and light leaks.

**Trial sizes.** Assuming a 3 m storey for calibration, try 0.05 cell for a 15 cm partition, 0.08 for 24 cm masonry and 0.12 for a 36 cm facade. Compare with existing 0.22 and 0.26 bands. Validate against player eye height, robot diameter, furniture, door swing or slide, and combat clearance. Preserve solid shafts, structural cores, machinery and deep shelving. Give windows a sill, frame and room-side finish. Keep exterior concrete continuous.

**Data constraints.** The generated palette has 255 block definitions and 196 distinct cell IDs across layers. The generator already reuses unused slots. Deduplicate identical variants and report capacity before painting. Never overwrite a referenced block. If the pilot exhausts IDs, separate placement rotation and finish overrides from the base shape in a versioned schema. Test editor save/reload and legacy export warnings before migration. Modify source plans and generators, never the generated world alone.

**Collision gate.** Test each orientation with player, guide, monsters, bullets, vision and sound through open and closed doors. A pair of locations inside one cell may be separated by a thin wall. Verify pathfinding can also reach the free space on both sides via a valid route. Check minimap, editor picking, shadows, ramp junctions and save/load. Reject corner cutting, invisible barriers and shooting through seams.

### 3 · Image quality experiments

- [x] Draw at display resolution by default, with a Fast setting that keeps the 1080-line cap.
- [ ] Check 16:9 and ultrawide. Compare at the same camera pose.
- [x] Filter opaque walls and floors with mipmaps and anisotropy. Keep sprites and color keys exact.
- [ ] Check grates, double glass, door overlays and monitors.
- [x] Load selected opaque surfaces at native size.
- [ ] Verify texel scale across I/L/T joins. Keep collision dimensions and footstep material independent from image size.
- [ ] Measure 60 seconds per setting after warm-up on the same GPU. Log median and p95 frame time, GPU readback, presentation, memory and first frame after a lift. A provisional 60 fps target gives 16.7 ms per frame. If transfers dominate, investigate direct GPU presentation before making native resolution the default.

### 4 · Shared material library and lighting

- [ ] Build a sample room with concrete, painted steel, glass, timber and vinyl beside a known model under sun, shadow and a moving lamp. Compare at equal exposure. Fix baked glare, scale and seams before adding detail.
- [ ] Give opaque architectural surfaces optional base color, roughness, metallic and normal maps using the existing shader where practical. Define color space, UV scale, normal orientation and footstep category in the catalog. Keep a plain color fallback. Concrete and painted surfaces should stay mostly matte. Limit strong reflections to exposed metal and glass. Check that sealed interiors do not reflect the sea.
- [x] Credit the scans used in the Armory.
- [ ] Record source, author, license, attribution, allowed redistribution, dimensions and conversion for every imported set. Prefer seamless scans with neutral lighting. Budget texture IDs and GPU memory before bulk import.
- [ ] Match fixtures to light pools, test contact shadows under props and retain enough contrast to spot enemies and pickups. Recheck the guide against both pale and dark walls. Review a moving sequence with sprites and models together.

### 5 · Rollout and release checks

Apply the approved treatment to Laboratory, Library and Vault, then polish the roof introduction and optional floors. Keep one reviewable commit per experiment. For each floor save a before/after pair, a short playthrough, a material list and outstanding issues. Regenerate the bundled demo, reopen it in the editor, run the engine tests and complete a fresh game with the guide, including a save/restore, an optional detour and a lift return. Recheck the original map separately.

**First review decision** — Does the Armory read as a working facility, can a player find triage, and do the thinner walls improve movement without breaking cover? Use those answers to decide which changes deserve a full rollout.

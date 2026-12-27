# Art & 3D Studio

Open **Creation & Pipeline → Art & 3D Studio** or use `#/studio?id=<card-id>`.
The picker follows the active character across Measure 2D, Lineup, Asset
boards, Cast, Figure Lab, 3D lineup and Edit 3D. **Alt+1** through **Alt+7** select these views.

## Edit and export a copy

1. Choose **Edit 3D** or open `#/studio?tab=edit&id=<card-id>`. Choose a
   version, then **Set ruler in lineup** to check the ground, heels and
   crown. Return with **Alt+7**. Studio uses that ruler only when the
   version and the SHA-256 of the model match. **Open GLB** instead
   loads a detached local draft, with glTF metres as the unit.
2. Compare the edited figure against a ghost or alongside the original.
   Adjust height, then width, depth and station height at the bust, waist
   and hips. **Copy Figure Lab** brings in the current measurement profile.
   The controls use the unmasked stature. The heel lift stays fixed and
   headwear moves with the crown. Where separate contours identify the
   torso, the effect fades laterally. Inspect sleeves and fused parts from
   several angles. Drafts stay in memory, keyed by source and digest.
3. **Export GLB** writes to a new path. Studio bakes static triangle meshes
   in world coordinates, keeps node transforms, indices, materials and UVs,
   updates normals and tangents, then reads back and checks the geometry.
   An unchanged export keeps the original bytes. Use Blender for skinning,
   animations, morphs, shared instances and compressed geometry. Return
   self-contained GLB files with unpacked triangles for inspection.

### Blender

Select **Sculpt**, **Split fused prop** or **Rig & weights**, then **Send
to Blender**. The chosen folder gets a fresh subfolder with `sent.glb`,
its digest and task instructions in `README.md`. Import the GLB in Blender,
keep its origin and units and export `return.glb` beside it. **Import return**
checks the sent file against this session's digest and opens the returned
geometry as a detached draft. Use **Open GLB** to inspect a file independently
after a restart. Neither path replaces a model or links a return to a card.

### Review card targets

**Review card** is available for a linked cast version. A confirmed ruler
allows height in whole centimetres. Select build, bust and height class
explicitly from the card schema. Widths and depths stay in the model.
**Preview exact changes** shows the Cast service's unified diff, current and
proposed card digests, source model digest and art locks. Missing or changed
lock hashes block approval. Safe Share can also prevent verification.

The cast freeze (#491) remains in force until UI-OVERHAUL-03 sign-off.
A signed-in Overseer must confirm sign-off and approve the displayed change.
Studio rechecks the account, model, art locks and diff before submitting.
The Cast service checks the expected card SHA-256 on save. Model export
and card approval are independent actions.

The offscreen tests use synthetic files and an in-memory Cast transport.
Set `STUDIO_TEST_BLENDER` to a Blender executable for a headless import
and export in `studio_blender_roundtrip`. Without it that test reports a skip.
The separate `studio_edit_gui_smoke` covers the local file handoff.

## Compare models in millimetres

1. Choose **3D lineup** or open `#/studio?tab=models&ids=first,second`.
   Check any set of members or choose **Full cast**. Each column has a
   version picker in the left panel when selected. The roster includes
   cards with models. Scroll horizontally for a large group.
2. Choose a camera or type a shared yaw. All figures use one orthographic
   scale and stand on the same zero line. Zoom into the selected station
   to see individual millimetre ticks. Drag the divider to enlarge the table.
3. Check the scale label. **Metres** follows the Figure Lab plausibility
   check against the card. **Card** fits the unmasked body to its known
   height. This is a calibration and cannot independently verify stature.
   Missing scale leaves the column blank. Use the manual metres override
   only when the file's metric units are independently known.
4. Set the headwear and heel exclusions in mm, or select **Crown** and
   **Floor** in turn and double-click the bare head and sole. Excluded
   geometry fades. Changing either exclusion or the basis resets manual
   marks. Check **Crown and floor checked** to release those two readings.
5. Select a station. Double-click the figure, or enter mm above the floor
   and press **Set line**. Eyes, chin, inseam (floor to crotch), knee and
   ankle need placement. The torso and shoulder searches suggest cuts at
   local extrema and refine the best neighbourhood in 1 mm steps.
   **Reset line** returns to the suggestion or clears a manual-only line.
6. Choose the reference for signed differences. **Contour** and
   **Silhouette** superimpose it on every other member. **Pin before**
   remembers the active mesh and ruler. Change versions or exclusions and
   use **Before ghost** to compare each member against its own snapshot.
   Unpinned columns have no before delta. These studies live in the current
   session and reload clears them. No card or model is written.

The table gives mm, then the signed difference from the reference, rounded
after subtraction. A tilde marks an inferred station or unchecked ruler.
Hover a cell for its source or the reason a reading is missing. Width and
depth follow file X and Z regardless of camera yaw. Girth traces the
closed central cross-section of the **visible mesh**, including clothing.
Separated shells are excluded. Open, branched, intersecting or suspiciously
wide or indented cuts can suppress a station. A truncated file suppresses
the whole measurement. A mesh alone cannot guarantee anatomical accuracy
to 1 mm, particularly with fused clothing, props or posed limbs.

The CPU reader optionally uses a local meshoptimizer shared library for
compressed variants. CMake looks in system locations and the local Blender
installation on Linux. A custom installation can supply
`-DRP_MESHOPT_LIBRARY=/path/to/libmeshoptimizer.so`. The uncompressed
reader works independently. The 3D lineup accepts up to six million
triangles per file and limits simultaneous loading and analysis to two.

For a read-only corpus check, run
`build/debug/screens/figure_lab/view3d/studio_anatomy_core_tests --survey`
from the dashboard build root. It uses a synthetic calibration card and
reports section availability, without assigning any real character a height.

## Measure and compare

1. Pick a concept lock and choose Front or Side. Drag crown, centre and
   floor onto the figure, then confirm the frame. Use a straight standing
   pose. Keep hats out of the crown mark. Wheel to zoom and press **F** to fit.
2. Move the eyes, chin, bust, waist, hips and knees. Dashed lines are
   suggestions. Crown to chin gives the head unit. Place both edges of
   a band to read width or depth. **Fit edges** uses the alpha envelope,
   which can include clothing, hair or props.
3. Use **Height line** to pin another character's height. Adjust the 2D
   tolerance to account for pose. Preview height and band changes over
   the original ghost. The signed height difference describes a proposed
   change on the original card scale. Band targets are grades where supplied.
4. **Silhouette** loads the chosen model on demand and projects the original
   mesh orthographically onto the frame. Switch Front or Side to match the
   lock. Headwear and footwear affect the mesh envelope.
5. Add characters to **Lineup** or open `#/studio?tab=lineup&ids=first,second`.
   The lineup uses the unwarped locks, one floor and a shared scale in cm.
   Double-click a column to calibrate it. Missing heights, unmarked frames
   and stale landmarks are shown separately from calibrated comparisons.

Frame and band edits use the existing Figure Lab landmark store. Eyes,
chin and knee guides are local dashboard preferences scoped to the character,
lock, view and image digest. Warp previews leave the image, model and card
untouched.

## Asset boards

Qt-free C++17 core porting `dashboard/src/screens/Studio.tsx` against `control/src/dashboard/review/studio.py`:
- Workflow list (`GET /workflows`), board list (`GET /studio/boards`), board creation (`POST /studio/boards`) with client-side validation mirroring `studio.py` (`asset_id`, `brief <= 1000`, `prompt <= 4000`, `0 <= seed <= 2147483647`).
- Human variant creation (`POST /studio/boards/{id}/variant`), local model assist (`POST /studio/boards/{id}/assist`), and human acceptance (`POST /studio/boards/{id}/accept`, `queue: false|true`).
- Case-insensitive board filtering (`asset_id`, `workflow`, `status`, `brief`) and workflow dropdown preservation.
- Verified by `studio_core_tests` (`ctest`) and `studio_live_test` against a real isolated local control server.

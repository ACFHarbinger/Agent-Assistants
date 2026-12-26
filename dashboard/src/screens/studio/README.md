# Art & 3D Studio

Open **Creation & Pipeline → Art & 3D Studio** or use `#/studio?id=<card-id>`.
The picker follows the active character across Measure 2D, Lineup, Asset
boards, Cast and Figure Lab. **Alt+1** through **Alt+5** select these views.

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

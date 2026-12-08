# sim3d: the 3D character page of the Module 2 interface

A small three.js page shown in a `QWebEngineView` (`src/figure_web_view.py`). It works
offline: three.js and the model are inside `sim3d.bundle.js`.

| File | What it is |
|---|---|
| `src/sim3d.ts` | Scene, model fixes (leg proportions, clothes), landmark overlay, knee labels and angle arcs, dashed camera leg, orbit and zoom. Port of `module4_mobile_app/web/sim3d.ts` |
| `src/retarget.ts` | Poses the rig from 33 world landmarks (hinge knees, encoder knee override). Port of `module4_mobile_app/src/sim/retarget.ts` |
| `src/landmarks.ts`, `src/palette.ts` | Landmark indices and colours, copied from Module 4 |
| `lowpolyboy.glb` | The team's low-poly rigged character (copy of the Module 4 model) |
| `sim3d.bundle.js` | **Built file**, committed: `node build.js` (three.js + model in one script) |
| `index.html` | Loads the bundle |

Python calls `window.sim3d.pose(...)` and `window.sim3d.reset()`; the page reports
`ready` / `error` through console messages that start with `SIM3D_STATUS`. The motion
maths (filtering, hold, rest pose, root) lives in `src/body_motion.py`, not here.

Rebuild after changing `src/` or the model (Node.js needed only for this):

```
npm install
node build.js          # node build.js --check fails if the bundle is out of date
```

three.js is MIT licensed.

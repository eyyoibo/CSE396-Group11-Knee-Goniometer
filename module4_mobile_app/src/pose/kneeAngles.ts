/**
 * @file kneeAngles.ts
 * @brief Knee flexion for the camera page (web/poseCamera.ts).
 *
 * The app measures the leg with libkg (LegTracker). A web view cannot call
 * libkg, so the page has its own flexion angle for the label it draws until
 * the app sends the filtered one. The formula is that of core/src/angles.c:
 *
 *   u = P_hip - P_knee,  v = P_ankle - P_knee          (pixel coordinates)
 *   theta = 180 - arccos( clip(u.v / (|u||v|), -1, 1) )  [deg]
 */

interface Point2 {
  x: number;
  y: number;
}

/** Flexion at `b` between segments b->a and b->c, in degrees; NaN if a segment has no length. */
export function flexionAngle(a: Point2, b: Point2, c: Point2): number {
  const ux = a.x - b.x;
  const uy = a.y - b.y;
  const vx = c.x - b.x;
  const vy = c.y - b.y;
  const nu = Math.hypot(ux, uy);
  const nv = Math.hypot(vx, vy);
  if (nu < 1e-6 || nv < 1e-6) {
    return Number.NaN;
  }
  const cos = Math.max(-1, Math.min(1, (ux * vx + uy * vy) / (nu * nv)));
  return 180 - (Math.acos(cos) * 180) / Math.PI;
}

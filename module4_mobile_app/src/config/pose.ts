/**
 * @file pose.ts
 * @brief Where the camera page loads MediaPipe from.
 *
 * The MediaPipe Tasks Vision runtime (wasm, ~15 MB) and the pose model
 * (lite ~5.5 MB, full ~9 MB) are downloaded the first time the camera
 * starts and then served from the web view's HTTP cache, so later sessions
 * work offline. The JavaScript part is bundled into the app
 * (src/generated/webBundles.ts); its version must match TASKS_VISION_VERSION.
 */

export const TASKS_VISION_VERSION = '1.3.0';

export const WASM_BASE = `https://cdn.jsdelivr.net/npm/@mediapipe/tasks-vision@${TASKS_VISION_VERSION}/wasm`;

export const MODEL_BASE = 'https://storage.googleapis.com/mediapipe-models/pose_landmarker';

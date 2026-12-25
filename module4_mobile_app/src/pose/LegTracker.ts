/**
 * @file LegTracker.ts
 * @brief Measures the leg in a camera frame (libkg), one call per frame.
 *
 * The C code picks the leg, measures it, smooths the angles for the screen
 * and queues the knee angle for the comparison with the encoder:
 *
 * - Leg: in automatic mode the one that faces the camera in a side view, the
 *   side with the higher mean visibility. It is kept until the other side is
 *   more visible by 0.15 for 15 frames in a row, so it does not flicker.
 * - Knee: 0 degrees is a straight leg, like the encoder. Valid only if hip,
 *   knee and ankle all have a visibility of at least 0.6.
 * - Ankle: + dorsiflexion (toes towards the shin), - plantarflexion.
 */

import {
  FRAME_VALUES, Kind, libkg, newState, SideIndex, sideName,
} from '../../modules/knee-goniometer';
import { CameraPairer } from '../comparison/LiveComparison';
import { Smoothing, SMOOTHING_CUTOFF_HZ } from './filters';
import { PoseFrame, Side } from './landmarks';

export interface TrackerOptions {
  legMode: 'auto' | Side;
  /** Delay of the camera, subtracted from the frame time for the comparison (ms). */
  latencyMs: number;
  metricsOn: 'raw' | 'smoothed';
}

export interface LegMeasurement {
  side: Side;
  /** The previous frame measured the other leg, or there was none. */
  changed: boolean;
  /** Knee flexion (deg); NaN when the leg is not visible enough. */
  knee: number;
  kneeSmooth: number;
  /** Smoothed ankle angle (deg); NaN when the foot is not visible enough. */
  ankle: number;
  /** Mean visibility of hip, knee and ankle. */
  visibility: number;
  /** Hip, knee and ankle all reached the visibility threshold. */
  valid: boolean;
}

export class LegTracker {
  private readonly state = newState(Kind.camera);

  private readonly input = new Float64Array(FRAME_VALUES);

  private readonly out = new Float64Array(7);

  /** Each measurement is queued in `pairer`. */
  constructor(private readonly pairer: CameraPairer) {
    libkg.cameraInit(this.state);
  }

  /** New filters for a smoothing level; the ankle always gets the light one. */
  setSmoothing(level: Smoothing, sampleHz: number): void {
    const ankle = level === 'off' ? 'off' : 'light';
    libkg.cameraSmoothing(this.state, SMOOTHING_CUTOFF_HZ[level], SMOOTHING_CUTOFF_HZ[ankle], sampleHz);
  }

  /** Forgets the measured leg; the filters start again with the next frame. */
  reset(): void {
    libkg.cameraReset(this.state);
  }

  process(frame: PoseFrame, options: TrackerOptions): LegMeasurement {
    const { input } = this;
    input[0] = frame.width;
    input[1] = frame.height;
    input[2] = options.legMode === 'auto' ? SideIndex.none : SideIndex[options.legMode];
    input[3] = frame.timestampMs - options.latencyMs;
    input[4] = options.metricsOn === 'raw' ? 1 : 0;
    frame.image.forEach((p, i) => {
      const at = 5 + 4 * i;
      input[at] = p.x;
      input[at + 1] = p.y;
      input[at + 2] = p.z;
      input[at + 3] = p.visibility;
    });
    libkg.cameraFrame(this.state, this.pairer.state, input, this.out);
    const [side, changed, knee, kneeSmooth, ankle, visibility, valid] = this.out;
    return {
      side: sideName(side), changed: changed === 1, knee, kneeSmooth, ankle, visibility, valid: valid === 1,
    };
  }
}

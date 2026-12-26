/**
 * @file bridge.test.js
 * @brief The four lists of functions (C header, JNI, Kotlin, TypeScript) agree.
 *
 * The compilers check each side alone. A name that differs between two sides
 * would only fail on the phone, at the first call.
 */

/* global __dirname, describe, expect, it, jest */
import fs from 'fs';
import path from 'path';

import {
  Kind, libkg, newState, PAIR_VALUES, PAIRER_CAPACITY, ROW_BYTES, ROW_VALUES,
} from '../index';

/** All constants by name; an object, because a namespace cannot be indexed. */
const kg = jest.requireActual('../index');

const read = (...parts) => fs.readFileSync(path.join(__dirname, '..', ...parts), 'utf8');
const KOTLIN = ['android', 'src', 'main', 'java', 'expo', 'modules', 'kneegoniometer'];

const camel = (name) => name.replace(/_(\w)/g, (_, c) => c.toUpperCase());

/** The first group of every match. */
const all = (text, pattern) => Array.from(text.matchAll(pattern), (m) => m[1]);

/** Parameter names of a declaration, without types. */
const count = (parameters) => parameters.split(',').filter((p) => p.trim() !== '').length;

const header = read('cpp', 'kg_mobile.h');
const names = all(header, /^\w+ kg_mobile_(\w+)\(/gm).map(camel).sort();

describe('functions of libkg', () => {
  it('are the same in C, JNI, Kotlin and TypeScript', () => {
    expect(names.length).toBeGreaterThan(20);
    expect(all(read('cpp', 'kg_mobile_jni.c'), /^JNI\(\w+, (\w+)\)/gm).sort()).toEqual(names);
    expect(all(read(...KOTLIN, 'LibKg.kt'), /external fun (\w+)/g).sort()).toEqual(names);
    expect(all(read(...KOTLIN, 'KneeGoniometerModule.kt'), /Function\("(\w+)"\)/g).sort()).toEqual(names);
    expect(all(read('src', 'LibKg.ts'), /^ {2}(\w+)\(/gm).sort()).toEqual(names);
    expect(Object.keys(libkg).sort()).toEqual(names);
  });

  it('take the same number of arguments', () => {
    const parameters = (text, pattern) => Object.fromEntries(
      Array.from(text.matchAll(pattern), (m) => [camel(m[1]), count(m[2])]),
    );
    const c = parameters(header, /^\w+ kg_mobile_(\w+)\(([^;]*)\);/gm);
    const jni = parameters(read('cpp', 'kg_mobile_jni.c'), /^JNI\(\w+, (\w+)\)\(JNIEnv \*env, jclass type,([^)]*)\)/gm);
    expect(jni).toEqual(c);
    expect(parameters(read(...KOTLIN, 'LibKg.kt'), /external fun (\w+)\(([^)]*)\)/g)).toEqual(c);
    expect(parameters(read('src', 'LibKg.ts'), /^ {2}(\w+)\(([^)]*)\)/gm)).toEqual(c);
    // Expo passes at most 8 arguments to a function.
    expect(Math.max(...Object.values(c))).toBeLessThanOrEqual(8);
  });
});

describe('memory', () => {
  it('has a size for every kind of object and none for others', () => {
    Object.values(Kind).forEach((kind) => expect(newState(kind).length).toBeGreaterThan(0));
    expect(libkg.stateSize(-1)).toBe(0);
    expect(libkg.stateSize(Object.keys(Kind).length)).toBe(0);
  });

  it('uses the array sizes of the C code', () => {
    expect(header).toContain(`#define KG_MOBILE_ROW_BYTES ${ROW_BYTES} `);
    const enums = Array.from(header.matchAll(/enum \{([^}]*)\}/g), (m) => count(m[1].replace(/\/\*.*?\*\//gs, '')) - 1);
    expect(enums).toContain(ROW_VALUES);
    expect(enums).toContain(PAIR_VALUES);
    const comparison = fs.readFileSync(path.join(__dirname, '..', '..', '..', '..', 'core', 'include', 'kg', 'comparison.h'), 'utf8');
    expect(comparison).toContain(`#define KG_PAIRER_CAPACITY ${PAIRER_CAPACITY} `);
  });
});

/** Every number of the enums and simple #defines of a C header, by its name. */
function constants(...files) {
  const values = {};
  const evaluate = (text) => {
    const plain = text.replace(/\b[A-Z]\w*\b/g, (name) => {
      if (!(name in values)) {
        throw new Error(name);
      }
      return String(values[name]);
    });
    return new Function(`return (${plain});`)();
  };
  files.forEach((file) => {
    const text = file.replace(/\/\*[\s\S]*?\*\//g, '');
    Array.from(text.matchAll(/^#define (\w+) (.+)$|enum \{([^}]*)\}/gm)).forEach(([, define, value, list]) => {
      if (define !== undefined) {
        try {
          values[define] = evaluate(value);
        } catch {
          // Not a number, for example a text.
        }
        return;
      }
      let next = 0;
      list.split(',').map((entry) => entry.trim()).filter((entry) => entry !== '').forEach((entry) => {
        const [name, explicit] = entry.split('=').map((part) => part.trim());
        next = explicit === undefined ? next : evaluate(explicit);
        values[name] = next;
        next += 1;
      });
    });
  });
  return values;
}

describe('places in the arrays', () => {
  const core = (name) => fs.readFileSync(path.join(__dirname, '..', '..', '..', '..', 'core', 'include', 'kg', name), 'utf8');
  const c = constants(core('body.h'), core('comparison.h'), core('figure2d.h'), core('side_pose.h'), core('movement.h'), core('zeroing.h'), header);
  const snake = (name) => name.replace(/[A-Z]/g, (letter) => `_${letter}`).toUpperCase();

  it.each([
    ['Kind', 'KG_MOBILE_'],
    ['ZeroState', 'KG_ZERO_'],
    ['CameraEvent', 'KG_CAMERA_'],
    ['BodyState', 'KG_BODY_'],
    ['Body', 'KG_MOBILE_BODY_'],
    ['Pose', 'KG_MOBILE_POSE_'],
    ['View', 'KG_MOBILE_VIEW_'],
    ['Draw', 'KG_MOBILE_DRAW_'],
    ['Layout', 'KG_MOBILE_LAYOUT_'],
    ['KneeSource', 'KG_KNEE_'],
    ['MovementKind', 'KG_MOVEMENT_'],
    ['MovementLegs', 'KG_LEGS_'],
    ['BuildResult', 'KG_BUILD_'],
    ['Match', 'KG_MATCH_'],
    ['Advice', 'KG_ADVICE_'],
    ['Phase', 'KG_SCORER_'],
    ['ScoreEvent', 'KG_EVENT_'],
    ['Sample', 'KG_MOBILE_SAMPLE_'],
    ['Info', 'KG_MOBILE_INFO_'],
    ['MovementText', 'KG_MOBILE_TEXT_'],
    ['Build', 'KG_MOBILE_BUILD_'],
    ['Built', 'KG_MOBILE_BUILT_'],
    ['Live', 'KG_MOBILE_LIVE_'],
    ['Score', 'KG_MOBILE_SCORE_'],
    ['Summary', 'KG_MOBILE_SUMMARY_'],
  ])('%s is the same as in C', (name, prefix) => {
    const expected = Object.fromEntries(Object.keys(kg[name]).map((key) => [key, c[prefix + snake(key)]]));
    expect(kg[name]).toEqual(expected);
  });

  it('has the limits of the C code', () => {
    expect(kg.ANGLES).toBe(c.KG_MOBILE_ANGLES);
    expect(kg.PERSON_VALUES).toBe(c.KG_MOBILE_PERSON_VALUES);
    expect(kg.PART_COUNT).toBe(c.KG_PART_COUNT);
    expect(kg.MOVEMENT_POINTS).toBe(c.KG_MOVEMENT_POINTS);
    expect(kg.MOVEMENT_MAX_RECORD_S).toBe(c.KG_MOVEMENT_MAX_RECORD_S);
    expect(kg.MOVEMENT_MAX_REPETITIONS).toBe(c.KG_MOVEMENT_MAX_REPETITIONS);
    expect(kg.MOVEMENT_MAX_HOLD_S).toBe(c.KG_MOVEMENT_MAX_HOLD_S);
    expect(kg.MOVEMENT_FILE_CAPACITY).toBe(c.KG_MOVEMENT_FILE_CAPACITY);
    expect(kg.MOVEMENT_NAME_BYTES).toBe(c.KG_MOVEMENT_NAME_CAPACITY - 1);
    expect(kg.MOVEMENT_DESCRIPTION_BYTES).toBe(c.KG_MOVEMENT_DESCRIPTION_CAPACITY - 1);
    expect(kg.MOVEMENT_UNCHECKED_LIMIT).toBe(c.KG_MOVEMENT_UNCHECKED_LIMIT);
    expect(kg.SUMMARY_WORK).toBe(kg.ROW_VALUES + 2);
  });
});

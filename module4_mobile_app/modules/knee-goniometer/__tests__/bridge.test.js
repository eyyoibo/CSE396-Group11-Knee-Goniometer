/**
 * @file bridge.test.js
 * @brief The four lists of functions (C header, JNI, Kotlin, TypeScript) agree.
 *
 * The compilers check each side alone. A name that differs between two sides
 * would only fail on the phone, at the first call.
 */

/* global __dirname, describe, expect, it */
import fs from 'fs';
import path from 'path';

import {
  Kind, libkg, newState, PAIR_VALUES, PAIRER_CAPACITY, ROW_BYTES, ROW_VALUES,
} from '../index';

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

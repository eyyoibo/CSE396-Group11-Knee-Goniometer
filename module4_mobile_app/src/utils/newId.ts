/**
 * @file newId.ts
 * @brief A random UUID for a person or a movement.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

import { uuid } from 'expo';

export const newId = (): string => uuid.v4();

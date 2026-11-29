/**
 * @file index.ts
 * @brief Expo entry point: registers the root component (src/App).
 *
 * registerRootComponent sets up the environment correctly whether the app
 * runs in Expo Go or in a local development build.
 */

import { registerRootComponent } from 'expo';

import App from './src/App';

registerRootComponent(App);

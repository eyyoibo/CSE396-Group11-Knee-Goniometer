/**
 * @file index.ts
 * @brief Expo giris noktasi: kok bileseni (src/App) kaydeder.
 *
 * registerRootComponent, uygulama Expo Go'da da yerel build'de de
 * calissa ortami dogru sekilde hazirlar.
 */

import { registerRootComponent } from 'expo';

import App from './src/App';

registerRootComponent(App);

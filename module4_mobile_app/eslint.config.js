// https://docs.expo.dev/guides/using-eslint/
const { defineConfig } = require('eslint/config');
const expoConfig = require('eslint-config-expo/flat');

module.exports = defineConfig([
  expoConfig,
  {
    files: ['src/**/*.tsx'],
    rules: {
      'no-restricted-imports': ['error', {
        paths: [{ name: 'react-native', importNames: ['Text'], message: 'Use components/ui/Text: it has the font of the app.' }],
      }],
    },
  },
  {
    ignores: ['dist/*', 'src/generated/*', 'modules/*/src/generated/*'],
  },
]);

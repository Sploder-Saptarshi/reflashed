import eslint from '@eslint/js';
import globals from 'globals';
import tseslint from 'typescript-eslint';

export default tseslint.config(
  { ignores: ['build/', 'node_modules/'] },
  eslint.configs.recommended,
  tseslint.configs.recommended,
  {
    rules: {
      eqeqeq: ['error', 'always', { null: 'ignore' }],
      curly: 'error',
      'object-shorthand': 'error',
      'prefer-template': 'off',
      '@typescript-eslint/no-unused-vars': ['error', { argsIgnorePattern: '^_', varsIgnorePattern: '^_' }],
      // a value that the lines before make sure of
      '@typescript-eslint/no-non-null-assertion': 'off',
    },
  },
  { files: ['tests/**', 'scripts/**', '*.js'], languageOptions: { globals: globals.node } },
);

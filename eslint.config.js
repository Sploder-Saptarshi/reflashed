import eslint from '@eslint/js';
import globals from 'globals';
import tseslint from 'typescript-eslint';

export default tseslint.config(
  { ignores: ['build/', 'node_modules/'] },
  eslint.configs.recommended,
  tseslint.configs.recommendedTypeChecked,
  { languageOptions: { parserOptions: { project: ['tsconfig.json', 'scripts/tsconfig.json'] } } },
  {
    rules: {
      eqeqeq: ['error', 'always', { null: 'ignore' }],
      curly: 'error',
      'object-shorthand': 'error',
      'prefer-template': 'off',
      '@typescript-eslint/no-unused-vars': ['error', { argsIgnorePattern: '^_', varsIgnorePattern: '^_' }],
      // a value that the lines before make sure of
      '@typescript-eslint/no-non-null-assertion': 'off',
      // event listeners may be async
      '@typescript-eslint/no-misused-promises': ['error', { checksVoidReturn: false }],
      // functions of a host object, and methods that are looked at but not called
      '@typescript-eslint/unbound-method': 'off',
      // what must return a promise need not wait for one
      '@typescript-eslint/require-await': 'off',
      // values of unknown type and functions that go into a text as they are
      '@typescript-eslint/no-base-to-string': 'off',
      '@typescript-eslint/restrict-plus-operands': 'off',
      '@typescript-eslint/restrict-template-expressions': 'off',
      // JSON, and what pages hand in
      '@typescript-eslint/no-unsafe-argument': 'off',
      '@typescript-eslint/no-unsafe-assignment': 'off',
      '@typescript-eslint/no-unsafe-call': 'off',
      '@typescript-eslint/no-unsafe-member-access': 'off',
      '@typescript-eslint/no-unsafe-return': 'off',
    },
  },
  {
    files: ['src/**', 'extension/src/**', 'userscript/**'],
    rules: {
      'no-restricted-syntax': [
        'error',
        {
          selector:
            "CallExpression[callee.object.name='Array'][callee.property.name='from'][arguments.length>1]",
          message: "Pages' own Array.from ignore the function (Prototype.js): listOf() or .map().",
        },
      ],
    },
  },
  { files: ['tests/**', 'scripts/**', '*.js'], languageOptions: { globals: globals.node } },
  { files: ['**/*.js'], ...tseslint.configs.disableTypeChecked },
);

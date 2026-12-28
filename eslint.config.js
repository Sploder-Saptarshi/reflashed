import eslint from '@eslint/js';
import globals from 'globals';
import tseslint from 'typescript-eslint';

// Imports between the source folders go one way (docs/ARCHITECTURE.md): each may import only the folders listed for it.
const FOLDERS = [
  'common',
  'gl',
  'windows',
  'player',
  'settings',
  'element',
  'takeover',
  'options-page',
  'testpage',
  'extension',
  'userscript',
  'site',
  'scripts',
  'tests',
];
const PLAYER = ['common', 'gl', 'windows', 'player'];
const ELEMENT = [...PLAYER, 'settings', 'element'];
const SHARED = [...ELEMENT, 'takeover', 'options-page'];
const MAY_IMPORT = {
  'src/common': [],
  'src/gl': ['common'],
  'src/windows': ['common'],
  'src/player': ['common', 'gl', 'windows'],
  'src/settings': PLAYER,
  'src/element': [...PLAYER, 'settings'],
  'src/takeover': ELEMENT,
  'src/options-page': ELEMENT,
  'src/testpage': PLAYER,
  'src/engine.ts': [...PLAYER, 'settings'],
  extension: SHARED,
  userscript: SHARED,
  site: SHARED,
};

const layers = Object.entries(MAY_IMPORT).map(([place, may]) => {
  const isFile = place.endsWith('.ts');
  const own = place.split('/').pop();
  const barred = FOLDERS.filter((folder) => folder !== own && !may.includes(folder)).join('|');
  // an import of another folder goes up first, but from a file in src/ itself
  const up = isFile ? '\\./' : '(\\.\\./)+(src/)?';
  // src/engine.ts is a file, not the folder of that name in player/host
  const engine = isFile ? '' : '|engine$';
  return {
    files: [isFile ? place : place + '/**'],
    rules: {
      'no-restricted-imports': [
        'error',
        {
          patterns: [
            {
              regex: `^${up}((${barred})(/|$)${engine})`,
              message: `${place} imports only ${may.join(', ') || 'itself'}: docs/ARCHITECTURE.md.`,
            },
          ],
        },
      ],
    },
  };
});

export default tseslint.config(
  { ignores: ['build/', 'node_modules/', '.claude/'] },
  eslint.configs.recommended,
  tseslint.configs.recommendedTypeChecked,
  {
    languageOptions: {
      parserOptions: {
        project: ['tsconfig.json', 'scripts/tsconfig.json'],
        tsconfigRootDir: import.meta.dirname,
      },
    },
  },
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
    },
  },
  // the tests take what the page under test hands them as it comes
  {
    files: ['tests/**'],
    rules: {
      '@typescript-eslint/no-unsafe-argument': 'off',
      '@typescript-eslint/no-unsafe-assignment': 'off',
      '@typescript-eslint/no-unsafe-call': 'off',
      '@typescript-eslint/no-unsafe-member-access': 'off',
      '@typescript-eslint/no-unsafe-return': 'off',
    },
  },
  {
    files: ['src/**', 'extension/src/**', 'userscript/**', 'site/**'],
    rules: {
      'no-restricted-globals': [
        'error',
        { name: 'structuredClone', message: 'Chrome 95 to 97 do not have it.' },
      ],
      'no-restricted-syntax': [
        'error',
        {
          selector:
            "CallExpression[callee.object.name='Array'][callee.property.name='from'], CallExpression[callee.property.name='reduce']",
          message: 'Pages have their own (Prototype.js, MooTools): spread, listOf(), sum() or .map().',
        },
        {
          selector:
            "BinaryExpression[operator='instanceof'][right.name=/^(Element|Node)$/], NewExpression[callee.name=/^(Image|Option)$/]",
          message: 'Pages have their own (Prototype.js, MooTools): .nodeType, document.createElement().',
        },
      ],
    },
  },
  ...layers,
  { files: ['tests/**', 'scripts/**', '*.js'], languageOptions: { globals: globals.node } },
  { files: ['site/**/*.js'], languageOptions: { globals: globals.browser } },
  { files: ['**/*.js'], ...tseslint.configs.disableTypeChecked },
);

// The extension's script in the page's own world: page/start.ts.

import { ask } from './page/bridge-client';
import { startPage } from './page/start';

startPage({ settings: () => ask('options') });

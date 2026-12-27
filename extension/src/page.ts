// The extension's script in the page's own world: src/takeover/page/start.ts.

import { ask } from '../../src/takeover/page/bridge-client';
import { startPage } from '../../src/takeover/page/start';

startPage({ settings: () => ask('options') });

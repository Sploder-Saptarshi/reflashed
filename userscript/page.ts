// The page's own world. Global Settings opens the settings page on the site (site/settings.ts).

import { ask } from '../src/takeover/page/bridge-client';
import { startPage } from '../src/takeover/page/start';

startPage({ remote: true, settings: () => ask('options') });

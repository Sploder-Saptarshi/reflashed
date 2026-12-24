// The page's own world. Global Settings opens the settings page on the site (site/settings.ts).

import { ask } from '../extension/src/page/bridge-client';
import { startPage } from '../extension/src/page/start';

startPage({ remote: true, settings: () => ask('options') });

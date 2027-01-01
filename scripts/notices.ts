// The licence and the notices that go with every built player.

import { cp } from 'node:fs/promises';
import path from 'node:path';
import { fromRoot } from './paths';

const NOTICES = {
  'LICENSE.txt': 'LICENSE',
  'NOTICE.txt': 'NOTICE.md',
  'LGPL-2.1.txt': 'licenses/LGPL-2.1.txt',
  'fonts-license.txt': 'src/assets/fonts/LICENSE',
};

export async function copyNotices(out: string): Promise<void> {
  await Promise.all(
    Object.entries(NOTICES).map(([name, source]) => cp(fromRoot(source), path.join(out, name))),
  );
}

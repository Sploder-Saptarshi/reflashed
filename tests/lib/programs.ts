// The programs of the system that some tests need.

import { spawnSync } from 'node:child_process';

export const hasProgram = (name: string) => !spawnSync(name, ['-version'], { stdio: 'ignore' }).error;

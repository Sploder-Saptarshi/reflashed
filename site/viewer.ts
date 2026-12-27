// The viewer: plays a movie that the visitor picks or drops, or ?swf=<address> (?jit=0: ActionScript 3 in the interpreter).

import type { ReflashedPlayer } from '../src/element/player-element';

interface Movie {
  bytes: Uint8Array;
  name: string;
  url: string;
}

/** The detail of a reflashed-state event. */
interface MovieState {
  state: string;
  message?: string;
}

const LOG_LIMIT = 20_000;

const byId = (id: string) => document.getElementById(id)!;

let current: ReflashedPlayer | null = null;

const showStatus = (text: string) => (byId('status').textContent = text);

function log(text: string): void {
  const element = byId('log');
  const all = element.textContent + text;
  element.textContent = all.length > LOG_LIMIT ? all.slice(-LOG_LIMIT / 2) : all;
}

function showState(name: string, { state, message }: MovieState): void {
  switch (state) {
    case 'running':
      showStatus(`Running ${name}`);
      log('started\n');
      break;
    case 'error':
      showStatus(`Error: ${message}`);
      log(`ERR ${message}\n`);
      break;
    default:
      showStatus('Loading the player (3 MB download, then compiling)...');
  }
}

async function play(movie: Movie): Promise<void> {
  if (current) {
    current.destroy();
    current.remove();
    log(`---- ${movie.name}\n`);
  }

  const player = window.Reflashed!.createPlayer();
  current = player;
  // without a size here it takes the stage's from the SWF, as the projector does
  player.style.cssText = 'border: 0; outline: 1px solid #888';
  player.onLog = log;
  player.addEventListener('reflashed-state', (event) => {
    if (current === player) {
      showState(movie.name, (event as CustomEvent<MovieState>).detail);
    }
  });
  byId('host').append(player);

  try {
    await player.load(movie);
  } catch {
    // showState() has told
  }

  if (current !== player) {
    player.destroy(); // another movie took its place while it loaded
  }
}

async function playFile(file: File | undefined): Promise<void> {
  if (file) {
    const bytes = new Uint8Array(await file.arrayBuffer());
    await play({ bytes, name: file.name, url: `file:///${encodeURIComponent(file.name)}` });
  }
}

async function playAddress(address: string): Promise<void> {
  try {
    const response = await fetch(address);
    if (!response.ok) {
      throw new Error(`HTTP ${response.status}`);
    }

    const bytes = new Uint8Array(await response.arrayBuffer());
    const name = address.split('/').pop()!.split('?')[0];
    await play({ bytes, name, url: address });
  } catch (error) {
    showStatus(`Cannot fetch ${address}: ${(error as Error).message}`);
  }
}

const pick = byId('pick') as HTMLInputElement;
pick.addEventListener('change', () => {
  void playFile(pick.files?.[0]);
  pick.value = ''; // so that the same file counts as a new choice
});

addEventListener('dragover', (event) => event.preventDefault());
addEventListener('drop', (event) => {
  event.preventDefault();
  void playFile(event.dataTransfer?.files[0]);
});

const address = new URLSearchParams(location.search).get('swf');
if (address) {
  void playAddress(address);
}

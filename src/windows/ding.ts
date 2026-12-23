// Windows' Default Beep (Windows 7: Windows Ding.wav), the one sound that the About box makes: Adobe's projector plays none
// itself, Windows does for each click on a window that a dialog blocks, starting it again. The file is fetched by
// reflashed/build/windows-ding.sh; without it there is no sound.

const FILE = 'ding.wav';

export interface SoundSource {
  assets?: string;
  asset?: (name: string) => Promise<ArrayBuffer>;
}

let sound: Promise<AudioBuffer | null> | null = null;
let context: AudioContext | null = null;
let playing: AudioBufferSourceNode | null = null;

async function readSound({ asset, assets }: SoundSource): Promise<ArrayBuffer> {
  if (asset) {
    // an extension may give its bytes in either form
    return new Uint8Array(await asset(FILE)).buffer;
  }

  const response = await fetch(new URL(FILE, assets || location.href).href);
  if (!response.ok) {
    throw new Error(`${FILE}: HTTP ${response.status}`);
  }

  return response.arrayBuffer();
}

/** So that the first click has its sound at once. */
export function loadDing(source: SoundSource): void {
  sound ??= readSound(source)
    .then((bytes) => new OfflineAudioContext(2, 1, 44100).decodeAudioData(bytes))
    .catch(() => null);
}

export async function playDing(): Promise<void> {
  const buffer = await sound;
  if (!buffer) {
    return;
  }

  context ??= new AudioContext();
  if (playing) {
    playing.onended = null;
    playing.stop();
  }

  playing = context.createBufferSource();
  playing.buffer = buffer;
  playing.connect(context.destination);
  playing.onended = () => {
    playing = null;
    void context!.suspend();
  };

  void context.resume();
  playing.start();
}

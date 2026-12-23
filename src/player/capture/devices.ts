// The browser's cameras, or its microphones: their order, their names, and what is known about using them.

export const CAMERA = 1;
export const MICROPHONE = 2;
/** The player's numbers, which also serve as bits for both. */
export type Kind = typeof CAMERA | typeof MICROPHONE;
export const KINDS: readonly Kind[] = [CAMERA, MICROPHONE];

/** Chrome lists these besides the microphones they stand for. */
const ALIAS = /^(default|communications)$/;

/** Chrome adds "(vendor:product)", which is not the device's name. */
const plainName = (device: MediaDeviceInfo) => device.label.replace(/ \([0-9a-f]{4}:[0-9a-f]{4}\)$/i, '');

const isPlaceholder = (device: MediaDeviceInfo) => !device.deviceId;

export class DeviceKind {
  readonly deviceKind: MediaDeviceKind;
  readonly permissionName: PermissionName;
  readonly trackKind: 'video' | 'audio';
  /** The name of a device the browser does not tell us. */
  private readonly label: 'Camera' | 'Microphone';

  devices: MediaDeviceInfo[] = [];
  /** The browser's answer. */
  permission: PermissionState = 'prompt';
  /** The device could not be opened, perhaps because another program has it. */
  isBusy = false;
  /** The movie has heard of the browser's "no". */
  isDenialReported = false;
  /** A track that nobody uses at the moment, kept for a while. */
  spareTrack: MediaStreamTrack | null = null;
  /** The device that the browser's question gave. */
  givenId = '';
  /** The device behind Chrome's "default". */
  private defaultId = '';

  constructor(
    readonly kind: Kind,
    /** The device chosen in the Settings panel, by name. */
    private readonly getChosenName: (setting: string) => string,
  ) {
    const isCamera = kind === CAMERA;
    this.deviceKind = isCamera ? 'videoinput' : 'audioinput';
    // TypeScript's list of permissions lacks some
    this.permissionName = (isCamera ? 'camera' : 'microphone') as PermissionName;
    this.trackKind = isCamera ? 'video' : 'audio';
    this.label = isCamera ? 'Camera' : 'Microphone';
  }

  get chosenName(): string {
    return this.getChosenName('default' + this.label);
  }

  /** A device's name, with a number when another before it has the same: the panel chooses by name. */
  nameOf(index: number): string {
    const device = this.devices.at(index);
    const name = device && plainName(device);
    if (!name) {
      return this.label + (index ? ` ${index + 1}` : '');
    }

    const earlier = this.devices.slice(0, index).filter((other) => plainName(other) === name).length;
    return earlier ? `${name} (${earlier + 1})` : name;
  }

  /** Takes the browser's list. Devices the movie has seen keep their places. */
  update(all: MediaDeviceInfo[]): void {
    let found = all.filter((device) => device.kind === this.deviceKind);
    const standard = found.find((device) => device.deviceId === 'default');
    const real = found.filter((device) => !ALIAS.test(device.deviceId));

    if (real.length) {
      found = real;
    }

    const behindDefault =
      standard &&
      (found.find((device) => device.label && standard.label.endsWith(device.label)) ??
        found.find((device) => device.groupId === standard.groupId));
    this.defaultId = behindDefault?.deviceId ?? '';

    if (this.devices.every(isPlaceholder)) {
      this.devices = this.withFirst(found, behindDefault);
      return;
    }

    const byId = (list: MediaDeviceInfo[], { deviceId }: MediaDeviceInfo) =>
      list.find((device) => device.deviceId === deviceId);

    this.devices = [
      ...this.devices.map((device) => byId(found, device) ?? device),
      ...found.filter((device) => !byId(this.devices, device)),
    ];
  }

  /** What to ask getUserMedia for to get this very device. (Chrome takes an ideal one for no wish at all.) */
  constraint(index: number): MediaTrackConstraints {
    const id = this.devices[index]?.deviceId;
    return id ? { deviceId: { exact: id } } : {};
  }

  /** Whether a track is this device's, as far as can be told. */
  isTrackOf(track: MediaStreamTrack, index: number): boolean {
    const wantedId = this.devices[index]?.deviceId;
    const trackId = track.getSettings().deviceId;

    if (!wantedId || !trackId || trackId === wantedId) {
      return true;
    }

    if (!ALIAS.test(trackId)) {
      return false;
    }

    return this.defaultId ? wantedId === this.defaultId : index === 0 && !this.chosenName;
  }

  /**
   * Until now there were placeholders at most, and the first is the one a movie has asked for already: the device
   * chosen in the panel, the one the browser's question gave, or the system's default.
   */
  private withFirst(found: MediaDeviceInfo[], behindDefault?: MediaDeviceInfo): MediaDeviceInfo[] {
    const chosen = this.devices.length ? this.chosenName : '';
    const givenId = ALIAS.test(this.givenId) ? this.defaultId : this.givenId;
    const first =
      found.find((device) => chosen && plainName(device) === chosen) ??
      found.find((device) => device.deviceId && device.deviceId === givenId) ??
      behindDefault;

    return first ? [first, ...found.filter((device) => device !== first)] : found;
  }
}

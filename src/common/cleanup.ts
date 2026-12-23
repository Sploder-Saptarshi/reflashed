// What has to be undone when something ends: listeners, timers, elements.

type EventMap = WindowEventMap & DocumentEventMap & HTMLElementEventMap;

export class Cleanup {
  private tasks: (() => void)[] = [];

  add(task: () => void): void {
    this.tasks.push(task);
  }

  listen<K extends keyof EventMap>(
    target: EventTarget,
    type: K,
    listener: (event: EventMap[K]) => void,
    options?: AddEventListenerOptions | boolean,
  ): void {
    target.addEventListener(type, listener as EventListener, options);
    this.add(() => target.removeEventListener(type, listener as EventListener, options));
  }

  run(): void {
    const { tasks } = this;
    this.tasks = [];
    tasks.forEach((task) => task());
  }
}

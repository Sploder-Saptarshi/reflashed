// What the player needs of the page around it.

/** Where getURL and navigateToURL go, as the browser's plug-in did them: NPN_GetURL and NPN_PostURL. */
export function openAddress(url: string, target: string, post?: Uint8Array | null, headers = ''): void {
  if (!post) {
    window.open(url, target);
    return;
  }

  const form = document.createElement('form');
  form.method = 'post';
  form.action = url;
  form.target = target;
  form.hidden = true;

  const addField = (name: string, value: string) => {
    const field = document.createElement('textarea');
    field.name = name;
    field.value = value;
    form.append(field);
  };

  const text = new TextDecoder().decode(post);
  const contentType = /^content-type:\s*([^\r\n]*)/im.exec(headers)?.[1];

  if (contentType && !/^application\/x-www-form-urlencoded/i.test(contentType)) {
    // anything else goes as the raw text, which a text/plain form sends as "name=value"
    form.enctype = 'text/plain';
    const [name, ...value] = text.split('=');
    addField(name, value.join('='));
  } else {
    new URLSearchParams(text).forEach((value, name) => addField(name, value));
  }

  document.body.append(form);
  // a field can be called "submit"
  HTMLFormElement.prototype.submit.call(form);
  form.remove();
}

/** The address of the outermost page; of another site's only the origin, or ''. */
export function topAddress(): string {
  try {
    return window.top!.location.href;
  } catch {
    // not in Firefox
    const origins: DOMStringList | undefined = location.ancestorOrigins;
    return origins?.length ? origins[origins.length - 1] + '/' : '';
  }
}

/** null when the browser does not let the page keep anything. */
export function localStorageOrNull(): Storage | null {
  try {
    return window.localStorage;
  } catch {
    return null;
  }
}

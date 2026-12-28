// Colours the site's code blocks as the pages are built, so that a visitor loads no highlighter. site.css has the
// colours.

import hljs from 'highlight.js/lib/core';
import javascript from 'highlight.js/lib/languages/javascript';
import nginx from 'highlight.js/lib/languages/nginx';
import xml from 'highlight.js/lib/languages/xml';

hljs.registerLanguage('javascript', javascript);
hljs.registerLanguage('nginx', nginx);
hljs.registerLanguage('html', xml);
// response headers, a host's _headers file and Content-Security-Policy, none of which highlight.js knows
hljs.registerLanguage('headers', () => ({
  contains: [
    { className: 'attribute', begin: /^\s*[A-Za-z-]+(?=:)|^[a-z]+-src\b/ },
    { className: 'string', begin: /'[^'\n]*'/ },
    { className: 'keyword', begin: /\b(?:data|blob):/ },
  ],
}));

const ENTITIES: Record<string, string> = {
  '&lt;': '<',
  '&gt;': '>',
  '&quot;': '"',
  '&#39;': "'",
  '&amp;': '&',
};

/** Every <code class="language-..."> of a page's HTML, coloured. An unknown language fails the build. */
export const highlightCode = (html: string) =>
  html.replace(
    /(<code class="language-([a-z]+)">)([\s\S]*?)(<\/code>)/g,
    (_, open: string, language: string, code: string, close: string) => {
      const text = code.replace(/&(?:lt|gt|quot|#39|amp);/g, (entity: string) => ENTITIES[entity]);
      return open + hljs.highlight(text, { language }).value + close;
    },
  );

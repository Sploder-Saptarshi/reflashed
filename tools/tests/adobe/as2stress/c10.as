stop(); var deep = {}; var cur = deep; for (var i = 0; i < 50000; i++) { cur.n = {}; cur = cur.n; } trace("deep"); deep = null; cur = null; trace("end");
